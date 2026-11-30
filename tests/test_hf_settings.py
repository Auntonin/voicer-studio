"""Unit tests for Hugging Face token validation in SettingsDialog._test_hf_token."""

import io
import json
import os
import urllib.error
from unittest.mock import MagicMock, patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest
from PySide6.QtWidgets import QApplication, QMessageBox

from core.i18n import tr
from gui.settings_dialog import SettingsDialog


@pytest.fixture
def qapp() -> QApplication:
    return QApplication.instance() or QApplication([])


@pytest.fixture
def settings_dialog(qapp: QApplication):
    dlg = SettingsDialog()
    yield dlg
    dlg.close()
    dlg.deleteLater()
    qapp.processEvents()


def _make_response(status: int, payload: dict | None = None) -> MagicMock:
    resp = MagicMock()
    resp.status = status
    if payload is not None:
        resp.read.return_value = json.dumps(payload).encode("utf-8")
    else:
        resp.read.return_value = b""
    resp.__enter__ = MagicMock(return_value=resp)
    resp.__exit__ = MagicMock(return_value=False)
    return resp


def test_hf_token_empty_shows_warning(settings_dialog: SettingsDialog):
    settings_dialog.edit_hf.setText("   ")
    with patch.object(QMessageBox, "warning") as mock_warn, \
            patch("urllib.request.urlopen") as mock_urlopen:
        settings_dialog._test_hf_token()

    mock_urlopen.assert_not_called()
    mock_warn.assert_called_once_with(
        settings_dialog,
        tr("cfg_token_required_title"),
        tr("cfg_token_required_msg"),
    )


def test_hf_token_valid_with_gated_access(settings_dialog: SettingsDialog):
    settings_dialog.edit_hf.setText("hf_test_valid_token")
    whoami_resp = _make_response(200, {"name": "tester_user"})
    gated_resp = _make_response(200)

    captured_requests = []

    def fake_urlopen(req, timeout=None):
        captured_requests.append((req, timeout))
        if req.full_url.endswith("/api/whoami-v2"):
            return whoami_resp
        return gated_resp

    with patch("urllib.request.urlopen", side_effect=fake_urlopen), \
            patch.object(QMessageBox, "information") as mock_info, \
            patch.object(QMessageBox, "warning") as mock_warn, \
            patch.object(QMessageBox, "critical") as mock_crit:
        settings_dialog._test_hf_token()

    assert len(captured_requests) == 2
    gated_req, gated_timeout = captured_requests[1]
    assert gated_req.get_method() == "HEAD"
    assert gated_req.full_url == "https://huggingface.co/pyannote/speaker-diarization-3.1/resolve/main/config.yaml"
    assert gated_req.get_header("Authorization") == "Bearer hf_test_valid_token"
    assert gated_timeout == 10

    mock_warn.assert_not_called()
    mock_crit.assert_not_called()
    mock_info.assert_called_once_with(
        settings_dialog,
        tr("cfg_token_success_title"),
        tr("cfg_token_ready_msg", name="tester_user"),
    )


def test_hf_token_valid_but_gated_403_warns(settings_dialog: SettingsDialog):
    settings_dialog.edit_hf.setText("hf_test_valid_token")
    whoami_resp = _make_response(200, {"name": "tester_user"})
    gated_err = urllib.error.HTTPError(
        url="https://huggingface.co/pyannote/speaker-diarization-3.1/resolve/main/config.yaml",
        code=403,
        msg="Forbidden",
        hdrs=None,
        fp=io.BytesIO(b""),
    )

    def fake_urlopen(req, timeout=None):
        if req.full_url.endswith("/api/whoami-v2"):
            return whoami_resp
        raise gated_err

    with patch("urllib.request.urlopen", side_effect=fake_urlopen), \
            patch.object(QMessageBox, "warning") as mock_warn, \
            patch.object(QMessageBox, "information") as mock_info, \
            patch.object(QMessageBox, "critical") as mock_crit:
        settings_dialog._test_hf_token()

    mock_info.assert_not_called()
    mock_crit.assert_not_called()
    mock_warn.assert_called_once_with(
        settings_dialog,
        tr("cfg_token_gated_warn_title"),
        tr("cfg_token_gated_warn_msg", name="tester_user"),
    )


def test_hf_token_valid_gated_network_error_still_succeeds(settings_dialog: SettingsDialog):
    settings_dialog.edit_hf.setText("hf_test_valid_token")
    whoami_resp = _make_response(200, {"name": "tester_user"})

    def fake_urlopen(req, timeout=None):
        if req.full_url.endswith("/api/whoami-v2"):
            return whoami_resp
        raise urllib.error.URLError("transient network error")

    with patch("urllib.request.urlopen", side_effect=fake_urlopen), \
            patch.object(QMessageBox, "information") as mock_info, \
            patch.object(QMessageBox, "warning") as mock_warn, \
            patch.object(QMessageBox, "critical") as mock_crit:
        settings_dialog._test_hf_token()

    mock_warn.assert_not_called()
    mock_crit.assert_not_called()
    mock_info.assert_called_once_with(
        settings_dialog,
        tr("cfg_token_success_title"),
        tr("cfg_token_success_msg", name="tester_user"),
    )


def test_hf_token_invalid_shows_critical(settings_dialog: SettingsDialog):
    settings_dialog.edit_hf.setText("hf_bad_token")
    auth_err = urllib.error.HTTPError(
        url="https://huggingface.co/api/whoami-v2",
        code=401,
        msg="Unauthorized",
        hdrs=None,
        fp=io.BytesIO(b""),
    )

    with patch("urllib.request.urlopen", side_effect=auth_err), \
            patch.object(QMessageBox, "critical") as mock_crit, \
            patch.object(QMessageBox, "information") as mock_info, \
            patch.object(QMessageBox, "warning") as mock_warn:
        settings_dialog._test_hf_token()

    mock_info.assert_not_called()
    mock_warn.assert_not_called()
    mock_crit.assert_called_once()
    args = mock_crit.call_args[0]
    assert args[0] is settings_dialog
    assert args[1] == tr("cfg_token_invalid_title")
