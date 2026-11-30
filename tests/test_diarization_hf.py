import logging
import sys
import tempfile
import types
import unittest
from dataclasses import dataclass
from pathlib import Path
from unittest.mock import MagicMock, patch

import numpy as np
import soundfile as sf
import torch

PROJECT_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(PROJECT_ROOT))

from core.diarization import SpeakerDiarizer
from core.models import DialogueItem, PipelineState


@dataclass
class _FakeSegment:
    start: float
    end: float


class _FakeAnnotation:
    def __init__(self, tracks):
        self._tracks = tracks

    def itertracks(self, yield_label=True):
        for start, end, speaker in self._tracks:
            yield _FakeSegment(start, end), None, speaker


class _FakeDiarizeOutput:
    def __init__(self, tracks):
        self.speaker_diarization = _FakeAnnotation(tracks)


def _make_fake_pyannote_module(from_pretrained_fn):
    pyannote_mod = types.ModuleType("pyannote")
    audio_mod = types.ModuleType("pyannote.audio")
    pipeline_cls = MagicMock()
    pipeline_cls.from_pretrained = from_pretrained_fn
    audio_mod.Pipeline = pipeline_cls
    pyannote_mod.audio = audio_mod
    return {"pyannote": pyannote_mod, "pyannote.audio": audio_mod}


class TestSpeakerDiarizerHF(unittest.TestCase):
    def test_from_pretrained_uses_token_first(self):
        mock_pipeline = MagicMock()
        calls = []

        def fake_from_pretrained(model_id, **kwargs):
            calls.append((model_id, kwargs))
            return mock_pipeline

        fake_mods = _make_fake_pyannote_module(fake_from_pretrained)
        with patch.dict(sys.modules, fake_mods):
            diarizer = SpeakerDiarizer(hf_token="hf_test_token", device="cpu")

        self.assertTrue(diarizer.available)
        self.assertIs(diarizer.pipeline, mock_pipeline)
        self.assertEqual(
            calls,
            [("pyannote/speaker-diarization-3.1", {"token": "hf_test_token"})],
        )
        mock_pipeline.to.assert_called_once()

    def test_from_pretrained_falls_back_to_use_auth_token_on_type_error(self):
        mock_pipeline = MagicMock()
        calls = []

        def fake_from_pretrained(model_id, **kwargs):
            calls.append((model_id, kwargs))
            if "token" in kwargs:
                raise TypeError("unexpected keyword argument 'token'")
            return mock_pipeline

        fake_mods = _make_fake_pyannote_module(fake_from_pretrained)
        with patch.dict(sys.modules, fake_mods):
            diarizer = SpeakerDiarizer(hf_token="hf_legacy_token", device="cpu")

        self.assertTrue(diarizer.available)
        self.assertIs(diarizer.pipeline, mock_pipeline)
        self.assertEqual(
            calls,
            [
                ("pyannote/speaker-diarization-3.1", {"token": "hf_legacy_token"}),
                ("pyannote/speaker-diarization-3.1", {"use_auth_token": "hf_legacy_token"}),
            ],
        )

    def test_from_pretrained_logs_gated_model_hint_on_401(self):
        def fake_from_pretrained(model_id, **kwargs):
            raise RuntimeError("401 Client Error: Unauthorized for url")

        fake_mods = _make_fake_pyannote_module(fake_from_pretrained)
        with patch.dict(sys.modules, fake_mods), self.assertLogs("core.diarization", level=logging.WARNING) as cm:
            diarizer = SpeakerDiarizer(hf_token="hf_bad_token", device="cpu")

        self.assertFalse(diarizer.available)
        self.assertIsNone(diarizer.pipeline)
        joined = "\n".join(cm.output)
        self.assertIn("gated model license", joined.lower())

    def test_pyannote_diarize_preloads_mono_wav_and_handles_diarize_output(self):
        sr = 16000
        samples = np.zeros(sr * 2, dtype=np.float32)

        with tempfile.TemporaryDirectory() as tmpdir:
            wav_path = Path(tmpdir) / "mono.wav"
            sf.write(str(wav_path), samples, sr)

            captured = {}

            def fake_pipeline(inp, min_speakers=None, max_speakers=None):
                captured["input"] = inp
                captured["min_speakers"] = min_speakers
                captured["max_speakers"] = max_speakers
                return _FakeDiarizeOutput([
                    (0.0, 1.0, "SPEAKER_B"),
                    (1.0, 2.0, "SPEAKER_A"),
                ])

            diarizer = SpeakerDiarizer(hf_token="")
            diarizer.available = True
            diarizer.pipeline = fake_pipeline

            state = PipelineState(
                dialogues=[
                    DialogueItem(index=1, speaker_id="SPEAKER_UNKNOWN", start=0.0, end=1.0),
                    DialogueItem(index=2, speaker_id="SPEAKER_UNKNOWN", start=1.0, end=2.0),
                ]
            )

            diarizer.diarize(wav_path, state, min_speakers=2, max_speakers=4)

        self.assertIsInstance(captured["input"], dict)
        self.assertEqual(captured["input"]["sample_rate"], sr)
        waveform = captured["input"]["waveform"]
        self.assertIsInstance(waveform, torch.Tensor)
        self.assertEqual(tuple(waveform.shape), (1, sr * 2))
        self.assertEqual(waveform.dtype, torch.float32)
        self.assertEqual(captured["min_speakers"], 2)
        self.assertEqual(captured["max_speakers"], 4)

        # Chronological remapping: SPEAKER_B appears first -> SPEAKER_00
        self.assertEqual(state.dialogues[0].speaker_id, "SPEAKER_00")
        self.assertEqual(state.dialogues[1].speaker_id, "SPEAKER_01")
        self.assertEqual(set(state.speakers.keys()), {"SPEAKER_00", "SPEAKER_01"})

    def test_pyannote_diarize_preloads_stereo_wav_and_handles_annotation_directly(self):
        sr = 16000
        samples = np.zeros((sr, 2), dtype=np.float32)

        with tempfile.TemporaryDirectory() as tmpdir:
            wav_path = Path(tmpdir) / "stereo.wav"
            sf.write(str(wav_path), samples, sr)

            captured = {}

            def fake_pipeline(inp, min_speakers=None, max_speakers=None):
                captured["input"] = inp
                return _FakeAnnotation([
                    (0.0, 0.5, "SPEAKER_01"),
                    (0.5, 1.0, "SPEAKER_00"),
                ])

            diarizer = SpeakerDiarizer(hf_token="")
            diarizer.available = True
            diarizer.pipeline = fake_pipeline

            state = PipelineState(
                dialogues=[
                    DialogueItem(index=1, speaker_id="SPEAKER_UNKNOWN", start=0.0, end=0.5),
                    DialogueItem(index=2, speaker_id="SPEAKER_UNKNOWN", start=0.5, end=1.0),
                ]
            )

            diarizer.diarize(wav_path, state)

        waveform = captured["input"]["waveform"]
        self.assertEqual(tuple(waveform.shape), (2, sr))
        self.assertEqual(state.dialogues[0].speaker_id, "SPEAKER_00")
        self.assertEqual(state.dialogues[1].speaker_id, "SPEAKER_01")

    def test_pyannote_diarize_falls_back_to_path_when_soundfile_fails(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            bad_path = Path(tmpdir) / "not_a_wav.mp3"
            bad_path.write_bytes(b"not valid audio")

            captured = {}

            def fake_pipeline(inp, min_speakers=None, max_speakers=None):
                captured["input"] = inp
                return _FakeAnnotation([(0.0, 1.0, "SPEAKER_00")])

            diarizer = SpeakerDiarizer(hf_token="")
            diarizer.available = True
            diarizer.pipeline = fake_pipeline

            state = PipelineState(
                dialogues=[DialogueItem(index=1, speaker_id="SPEAKER_UNKNOWN", start=0.0, end=1.0)]
            )

            diarizer.diarize(bad_path, state)

        self.assertEqual(captured["input"], str(bad_path))
        self.assertEqual(state.dialogues[0].speaker_id, "SPEAKER_00")

    def test_graceful_fallback_to_clustering_without_token(self):
        diarizer = SpeakerDiarizer(hf_token="")
        self.assertFalse(diarizer.available)
        self.assertIsNone(diarizer.pipeline)

        state = PipelineState(
            dialogues=[DialogueItem(index=1, speaker_id="SPEAKER_UNKNOWN", start=0.0, end=1.0)]
        )
        with patch.object(diarizer, "_cluster_diarize") as mock_cluster:
            diarizer.diarize(Path("dummy.wav"), state)
            mock_cluster.assert_called_once()

    def test_graceful_fallback_to_clustering_when_pyannote_raises(self):
        diarizer = SpeakerDiarizer(hf_token="")
        diarizer.available = True
        diarizer.pipeline = MagicMock(side_effect=RuntimeError("pyannote failure"))

        state = PipelineState(
            dialogues=[DialogueItem(index=1, speaker_id="SPEAKER_UNKNOWN", start=0.0, end=1.0)]
        )
        with patch.object(diarizer, "_cluster_diarize") as mock_cluster:
            diarizer.diarize(Path("dummy.wav"), state)
            mock_cluster.assert_called_once()


if __name__ == "__main__":
    unittest.main()
