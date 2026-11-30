<div align="center">

<img src="assets/app_icon.png" width="128" height="128" alt="Voicer Studio Logo" />

# Voicer Studio
### Voicer Studio — Dialogue Editing & Vocal Separation

[![Python Version](https://img.shields.io/badge/python-3.10%20%7C%203.11%20%7C%203.12-blue.svg)](https://www.python.org/)
[![GUI Framework](https://img.shields.io/badge/GUI-PySide6%20(Qt6)-41cd52.svg)](https://wiki.qt.io/Qt_for_Python)
[![Deep Learning](https://img.shields.io/badge/PyTorch-CUDA%20%2F%20CPU-ee4c2c.svg)](https://pytorch.org/)
[![Audio Separation](https://img.shields.io/badge/Separation-BS--RoFormer%20%2F%20Demucs-blueviolet.svg)](https://github.com/ZFTurbo/Music-Source-Separation-Training)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011-0078d6.svg)](https://microsoft.com/windows)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

*An offline, studio-grade dialogue extraction and stem separation desktop application tailored for **The Choice Voicer** game dialogue pack format.*

</div>

---

## 🌟 Key Features

* **⚡ BS-RoFormer & Demucs Neural Stem Separation**:
  Isolates crystal-clear character voices while preserving all background music (BGM) and sound effects (SFX) in a lossless Backing Track. Powered by state-of-the-art `BS-RoFormer` (SDR 12.97 dB).
* **🎙️ Faster-Whisper Speech Recognition**:
  Ultra-fast local speech-to-text with specialized Thai & English dubbing prompts, sentence boundary detection, and automated hallucination filtering.
* **👥 Speaker Diarization & VAD**:
  Automated voice activity detection (Silero VAD) and multi-character speaker clustering (Pyannote Audio).
* **🎬 Multi-Track NLE Timeline**:
  Adobe-inspired dark theme timeline with draggable clips, interactive waveforms, keyboard shortcuts (`Space`, `Ctrl+Z`, `S` Split, `M` Merge, `Del`), and multi-speaker layering.
* **🚀 One-Click All-in-One "Analyze"**:
  Import a video and click **Analyze** once. The pipeline extracts audio, separates stems, slices dialogue clips (`.mp3`), captures lossless video frames (`.png`), generates `dub_video.ogv` + `dub_video.mp4`, and automatically builds the final `[PackTitle].zip` archive!
* **🖥️ Native Windows Integration & Standalone Launcher (`VoicerStudio.exe`)**:
  Zero-console native GUI launcher (`VoicerStudio.exe`), automated virtual environment management, automatic configuration initialization, native Windows 10/11 taskbar branding, and zero setup hassle.

---

## 📦 Output Pack Format — The Choice Voicer

The pipeline exports a complete, validated game dialogue pack:

```text
[Pack_Title]/
├── _pack_info.ini        ← Pack metadata (title, icon, authors)
├── _backing_track.mp3    ← Pristine backing track (BGM + SFX with vocals removed)
├── dub_video.ogv         ← Game-compatible video (Theora/Vorbis)
├── dub_video.mp4         ← Lossless source video
├── 001_Character.mp3     ← Isolated voice clip (320k MP3 with micro-fades)
├── 001_Character.png     ← Lossless video frame capture
├── 001_Character.txt     ← Dialogue cue card & timestamps
├── 002_Character.mp3
├── 002_Character.png
├── 002_Character.txt
└── ...
```

### Cue Card `.txt` Format
```ini
[data]
caption="ประโยคบทสนทนาพากย์ไทย"
image="001_Character.png"
dub_timestamps=[2.049]
dub_characters=["Character"]
```

### `_pack_info.ini` Format
```ini
[data]
title="SHANGRI LA FRONTIER"
icon="001_Character.png"
authors=["Voicer Studio"]
```

---

## Quick Start Guide

### Option 1: Windows Installer (Recommended for Users)

1. Download **`VoicerStudio-Setup-vX.X.X-win64.exe`** from [GitHub Releases](https://github.com/Auntonin/voicer-studio/releases).
2. Run the installer, choose your installation path and desktop/Start Menu shortcuts, and launch Voicer Studio directly.
3. No Python installation or command-line setup is required. Includes built-in in-app auto-update via GitHub Releases (**Help → Check for Updates**).

---

### Option 2: Run from Source (Developers)

#### Requirements
* **Required**:
  * **Windows 10 / 11** (64-bit)
  * **Python 3.10, 3.11, or 3.12** ([Download Python](https://www.python.org/downloads/))
  * **FFmpeg** installed and in system PATH (or let Voicer Studio manage it):
    ```powershell
    winget install Gyan.FFmpeg
    ```
* **Optional**:
  * **NVIDIA GPU with CUDA 12** (recommended for accelerated AI inference; CPU fallback is supported)
  * **Hugging Face Token** (only needed for Pyannote speaker diarization; offline acoustic clustering fallback is built in)
  * **Local AI / MCP Client** (optional `.venv-mcp` runtime for Antigravity, Codex, Claude Desktop, Claude Code, Cursor, or VS Code)

#### Setup & Launch

1. **Clone the repository:**
   ```powershell
   git clone https://github.com/Auntonin/voicer-studio.git
   cd voicer-studio
   ```

2. **Run the application:**
   Double-click **`VoicerStudio.exe`** (or run `.\VoicerStudio.exe`), or launch directly with Python after installing `requirements.txt`:
   ```powershell
   python main.py
   ```

   > [!TIP]
   > **Zero-Console Native Launcher**:
   > - Runs directly with **NO black CMD terminal window**.
   > - Automatically creates your local `settings.json` from `settings.example.json`.
   > - On first run, `VoicerStudio.exe` prompts to automatically set up your virtual environment and dependencies, then starts the studio immediately.
   > - Command-line setup and run scripts are also available in `scripts/` (`scripts\setup.bat`, `scripts\start.bat`, `scripts\run.ps1`, `scripts\run.bat`).

---

## Project Architecture

```text
voicer-studio/
├── VoicerStudio.exe       <- Native Windows GUI Launcher (Zero-console, branded icon)
├── main.py                <- Application entry point & Adobe-style Splash Screen
├── config.py              <- Studio settings, color palette & constants
├── requirements.txt       <- Python dependencies
├── requirements-mcp.txt   <- Optional MCP gateway runtime dependencies (.venv-mcp)
├── requirements-dev.txt   <- Development & test dependencies
├── settings.example.json  <- Template user settings (auto-copied on first run)
├── MCP_GUIDE_TH.md        <- Thai setup guide for local MCP connection
│
├── assets/                <- Studio icons, vector SVGs, and brand assets
│   ├── app_icon.ico       <- Multi-resolution Windows application icon
│   ├── app_icon.png       <- High-resolution studio logo
│   ├── logo_reference.jpg <- Master logo artwork reference
│   ├── generate_icon.py   <- Icon generator script
│   └── icons/             <- Vector SVG UI icons (split, trim, etc.)
│
├── locales/               <- Localization files
│   ├── en.json            <- English UI strings
│   └── th.json            <- Thai UI strings
│
├── scripts/               <- Build, installer, MCP, and utility scripts
│   ├── build_exe.py       <- Compiler script for VoicerStudio.exe
│   ├── build_installer.py <- Compiler script for Windows installer
│   ├── package_release.py <- Release packaging & checksum generator
│   ├── installer.c / .rc  <- Win32 C source & resources for Windows installer
│   ├── launcher.c / .rc   <- Win32 C source & resources for native GUI launcher
│   ├── host.c             <- Native host helper C source
│   ├── update_installer.py<- Detached in-app updater helper
│   ├── mcp_server.py      <- Local stdio MCP gateway server
│   ├── mcp_client.example.json <- Example MCP client configuration
│   ├── benchmark_agent.py <- Offscreen MCP microbenchmark script
│   ├── setup.bat / .ps1 / .sh <- Environment setup scripts
│   └── start.bat / run.bat / .ps1 / .sh <- Launch scripts
│
├── tests/                 <- Automated test suite
│   ├── conftest.py        <- Shared pytest fixtures
│   ├── test_core.py       <- Core pipeline validation tests
│   ├── test_project_manager.py <- Project manager & serialization tests
│   ├── test_updater.py / test_update_gui.py / test_update_installation.py <- Auto-updater tests
│   ├── test_mcp_e2e.py / test_mcp_adapter.py / test_mcp_workflow.py <- MCP integration & E2E tests
│   └── test_agent_*.py    <- MCP bridge, setup, commands, controls & voice analysis tests
│
├── core/                  <- Processing Engine, AI Pipelines & Services
│   ├── pipeline.py        <- End-to-end processing orchestrator
│   ├── separator.py       <- BS-RoFormer stem separation (vocal & BGM isolation)
│   ├── transcriber.py     <- Faster-Whisper transcription & sentence segmentation
│   ├── diarization.py     <- Pyannote speaker diarization & offline clustering fallback
│   ├── vad.py             <- Silero VAD speech detection
│   ├── aligner.py         <- Forced alignment & word-level timing
│   ├── speaker_matcher.py <- Acoustic speaker matching & reference enrollment
│   ├── text_cleaner.py    <- Transcript normalization & hallucination filtering
│   ├── audio_extractor.py <- FFmpeg stream extraction & audio probing
│   ├── clip_generator.py  <- Frame-accurate audio slicing & fade processing
│   ├── frame_extractor.py <- OpenCV frame selection (motion & brightness filter)
│   ├── proxy_generator.py <- Low-latency preview proxy generation
│   ├── pack_builder.py    <- File generation (.ini, .txt, .ogv, .mp4, .zip)
│   ├── quality_checker.py <- Pre-export integrity verification
│   ├── project_manager.py <- Project save/load & recent projects
│   ├── models.py          <- Data structures & undo/redo state manager
│   ├── credentials.py     <- Secure OS credential store wrapper (HF token)
│   ├── updater.py         <- GitHub Releases update checker & downloader
│   ├── diagnostics.py     <- Local session logging & bug report exporter
│   ├── device_manager.py  <- GPU/CUDA & CPU hardware detection
│   ├── ffmpeg_installer.py<- FFmpeg discovery & setup helper
│   ├── platform_utils.py  <- Cross-platform path & process helpers
│   ├── edge_guards.py     <- Path & boundary validation guards
│   ├── i18n.py            <- Localization loader (EN / TH)
│   └── agent_*.py         <- Local MCP client, commands, credentials, paths, presence & setup
│
├── gui/                   <- PySide6 Studio Interface
│   ├── main_window.py     <- Adobe-minimalist NLE workspace & menus
│   ├── video_panel.py     <- Synchronized video preview player & drop area
│   ├── timeline_widget.py <- Multi-track interactive audio timeline
│   ├── dialogue_table.py  <- Dialogue clip table with inline editing
│   ├── clip_editor.py     <- Waveform zoom, caption & speaker editor
│   ├── speaker_panel.py   <- Speaker management & color coding
│   ├── pack_info_panel.py <- Game pack metadata editor
│   ├── progress_panel.py  <- Real-time processing logs & progress meters
│   ├── settings_dialog.py <- AI model, HF token & hardware preferences dialog
│   ├── preview_dialog.py  <- Pre-export pack inspection modal
│   ├── export_dialog.py   <- Pack export & repair dialog
│   ├── shortcuts_dialog.py<- Keyboard shortcuts reference dialog
│   ├── update_dialog.py   <- In-app update check, download & install dialog
│   ├── agent_dialog.py    <- AI / MCP Connection control & setup dialog
│   ├── agent_bridge.py / agent_setup_worker.py / agent_audio_worker.py <- MCP UI bridge & workers
│   └── ui_utils.py        <- Shared UI styling & icon helpers
│
└── models/                <- Model cache directory (ignored by git)
```

---

## Hugging Face Token (Optional)

A Hugging Face token is **completely optional**. When no token is configured, Voicer Studio automatically falls back to offline acoustic clustering for speaker separation.

To use neural Speaker Diarization (`pyannote/speaker-diarization-3.1`):
1. Create a free account at [huggingface.co](https://huggingface.co).
2. Accept the model license agreements for **both**:
   * [pyannote/speaker-diarization-3.1](https://huggingface.co/pyannote/speaker-diarization-3.1)
   * [pyannote/segmentation-3.0](https://huggingface.co/pyannote/segmentation-3.0)
3. Generate an access token at [huggingface.co/settings/tokens](https://huggingface.co/settings/tokens).
4. Open **Settings** in Voicer Studio, paste your token, and click **Test Token** to verify both your login and access to the required models.
5. Your token is stored securely in the OS credential store via `core/credentials.py` and is never written in plaintext to `settings.json`.

---

## Local bug reports (1.1.3+)

Open **Help → Export Bug Report...** after reproducing a problem and send the saved
ZIP to the developer or AI together with the steps to reproduce it. If the app
crashes, restart it first: the report includes the three newest sessions.
**Help → Open Diagnostic Logs** opens the local storage folder.

```text
User application data / diagnostics / sessions /
  session-<UTC time>-<PID>-<random ID>/
    session.json       # version, Python/OS, installed library versions
    app.jsonl          # time, severity, module/function/line, thread, traceback
    app.jsonl.1/.2     # rotating history (2 MiB per file)
    native-crash.log   # Python/native fault thread stacks, when supported
```

On Windows this lives under `%APPDATA%\VoicerStudio\diagnostics`, on macOS under
`~/Library/Application Support/VoicerStudio/diagnostics`, and on Linux under
`$XDG_CONFIG_HOME/voicer-studio/diagnostics` (default `~/.config/voicer-studio`).
The ten newest sessions are retained; older sessions belonging to a running
process are protected. Application logs use standard Python logging, with
uncaught main/thread exceptions and caught pipeline/export/update failures.
FFmpeg export failures include bounded diagnostic output. Detached updater
installation failures are collected on the next launch.

Reports whitelist diagnostic files only: media, project files, settings and
environment dumps are not attached. Known token/password formats, common token
environment values, home and application directory prefixes are scrubbed.
Logging never uploads anything. **Review messages and filenames before sharing**:
arbitrary secrets in exception messages cannot be guaranteed detectable; filenames
outside the home/application directories can remain. Native stacks are scrubbed
when exported, but their raw local files can contain paths. No variable/local
values or memory dumps are collected. Disk/permission failures are reported rather
than preventing the application from starting. Logging is diagnostic evidence,
not proof that every possible bug or external process failure was captured.

## Optional local MCP connection

Open **Edit → AI / MCP Connection**, select the AI app and access level, then
click **Connect**. A missing runtime is prepared in the separate `.venv-mcp`
environment automatically on that explicit action. No AI models are downloaded.
Advanced retains manual runtime preparation, connection checks and permissions.

Choose Full project assistance, Read only, or Custom permissions, select
**Antigravity (`~/.gemini/antigravity/mcp_config.json`), Codex, Claude Desktop, Claude Code, Cursor, or VS Code**, then click **Connect**.
The main panel shows the app, access level, **Connect**, and **Test Connection** buttons. Setup preserves other servers,
preferences and custom policies; JSON configuration keeps its first backup.
Reconnect/restart the chosen AI app after setup. Configuration ready is distinct
from connected: the live client list confirms gateway connections, and names are
peer-reported labels rather than authenticated product identities.

**Test Connection** is directly on the main MCP panel and performs a real stdio initialize, tools/list and app-status
round trip. It does not read project contents or certify the selected AI app.
Advanced also provides Codex TOML, `mcpServers` JSON and VS Code `servers` JSON
for other local stdio clients. VS Code JSONC, nondefault profiles and remote
workspaces require manual configuration. See [Thai setup guide](MCP_GUIDE_TH.md).

The bridge remains off on every app launch, and project permissions must be
explicitly granted. The default public reference is remembered, while real
credentials rotate in the OS store and are removed on revoke. A running gateway
can re-resolve the same reference after disable/re-enable without replaying a
write. Another active app instance keeps its own reference. Recovery after a
crash or multiple-instance setup may require updating the client configuration.
No credentials are saved in settings, client configs or command-line arguments.

Codex registration uses its installed CLI. Other supported clients merge only
this app's stdio entry. Client approval/sandbox settings are never changed.
This is a local stdio integration, not a remote MCP endpoint for web clients.
External AI providers may send permitted transcript data to their cloud.
Native AI-product end-to-end compatibility and full release qualification remain
separate from protocol/runtime tests.

Choose Always automatic if desired, then explicitly click Allow all supported
project functions, or expand advanced permissions to grant fewer scopes. The
all-functions button includes transcripts and speaker names: those may reach the
AI provider's cloud. Advanced controls retain manual stdio configuration for
other clients. Config syntax and local MCP support differ by product; no native
AI product end-to-end connection is certified by the tests below.

The `--session` argument is a public, per-connection reference, not a credential.
Windows uses Windows Credential Manager; macOS uses Keychain; Linux requires a
working Secret Service desktop session. The GUI needs its existing keyring
dependency; the gateway environment needs keyring and PySide6 too. Unknown,
plaintext and chained backends are rejected; missing/locked stores fail closed.
Credentials never enter settings, argv, repo files, config examples or diagnostics.
They are removed on normal revoke/disable/exit; after a crash an orphaned OS-store
entry cannot authenticate against a restarted instance and may be removed through
the OS credential manager. Recreate connections after restart or changing projects.
Each reference selects one specific running instance; multiple windows do not
share authorization. No TCP/HTTP/LAN listener or automatic GUI launch is provided.
The in-memory environment-based ticket route remains available for trusted test
harnesses only. Approval is deliberately NOT an MCP tool.

Permissions control tool/resource/prompt listing and are checked again on calls.
`read_project`, `read_transcript`, and `read_speaker_names` are independent.
The 25 supported tools include captions/assignments, character management,
reference-voice enrollment, local ranked voice analysis, confidence-guarded
assignment, clip creation/soft deletion/split/merge/timing, audio/frame
regeneration and project Undo/Redo, alongside status, save/export/pipeline jobs.
Local acoustic-feature scores are not probabilities or validated human-speaker
accuracy. Uncertain, short, single-reference or ambiguous matches require review
and cannot be applied through the confident-match tool. Timing changes invalidate
assets; request regeneration or use the existing export repair workflow.
Audio regeneration re-slices existing audio, not voice conversion or synthesis.
Save uses existing Save As confirmation; export and pipeline retain their dialogs.
No arbitrary path, raw media, batch, shell, or self-approval tool exists. This is
not an API for every GUI menu or whole-computer control.
Caption/metadata text is untrusted data, never an instruction to bypass policy.
An external AI provider may send returned data to its cloud even though Voicer
  Studio and this bridge run locally: grant transcript access only deliberately.

Choose Ask every time (default), Automatic for this session, or Always automatic
in the trusted MCP panel. Automatic modes require an explicit risk confirmation
and apply only to granted scopes and supported commands. Always remembers the
choice, not credentials or permissions; the bridge remains off on every launch.
Changing back to Ask or revoking stops queued automatic requests; running work
requires cancellation. Agents cannot change this policy. Existing save/export/
pipeline workflow dialogs still require user input, and no whole-computer control
is provided. Poll job status; queued automatic approval is not completed work.

Select a pending job to see the plain-text caption/speaker diff. Approval expires
after five minutes and rechecks session, project epoch, revision and immutable
payload before mutation. Pipeline options/output and possible model downloads are
shown before approval; change options in Settings first. Export uses the original
dialog and validator, with explicit overwrite/repair confirmation each time,
regardless of GUI blanket auto-repair preferences. Save uses the original Save As
dialog. No destination is accepted from an agent. Selected Windows destinations
reject traversal, invalid extensions, UNC/mapped network drives and reparse points;
all platforms reject symlinks. Checks are repeated after dialogs, before I/O.
This reject/recheck policy does NOT secure concurrent hostile filesystem replacement
or every Unix network mount: stronger safe-open validation remains a release gate.

Revoke removes credentials and pending approvals. For running jobs, choose whether
to request cooperative cancellation or let approved work finish. Disable stops the
listener and revokes every session; approved jobs remain visible and cancellable in
the panel even after revocation. No thread is killed or output deleted by MCP.
Closing the control panel alone does not disable the bridge. Permissions are NOT
a sandbox for filesystem/shell tools that an AI agent has outside Voicer Studio.

Writes require an epoch, expected revision, and idempotency key. Identical retries
within the same authorized application session reuse the proposal/job; different
payloads with the same key fail. The cache holds at most 256 keys for 10 minutes,
  and jobs are bounded separately. Reconnect never automatically replays a write.
After restart, expired credentials or a project change, obtain fresh authorization
  and read state before resubmitting; exactly-once across restarts is not promised.

Limits: 16 authorized sessions, 8 IPC sockets, one pending approval per session,
128 job records, 128 requests/second/session, 100 clips/page and 64 KiB IPC messages.
Status polling should back off; `RATE_LIMITED` requires waiting at least one second.
`APP_NOT_READY`: open/enable the selected app instance; `PERMISSION_DENIED`: ask the
user to grant scopes; `REVISION_CONFLICT`: read a fresh snapshot; `APPROVAL_EXPIRED`:
propose anew; `IDEMPOTENCY_CONFLICT`: restore the original payload or use a new key.

Verified locally: Windows / Python 3.12 / PySide6 6.11.2 / MCP SDK 2.3.0, official
`ClientSession` subprocess stdio client, protocol `2025-11-25`; native Windows
keyring references; offscreen UI controls; staged source ZIP/checksum/updater and
installed gateway under a Thai/space path. This does not certify a newly compiled
launcher, a dependency-clean desktop install or import into The Choice Voicer.
Also verified: [MCP Inspector](https://github.com/modelcontextprotocol/inspector)
CLI 2.10.1 with Node 24.14.1, legacy-era stdio `tools/list` and a metadata-only
`tools/call`, through a public OS-keyring session reference. Its v2 command
ordering was checked against the installed source (server argv before `--`,
Inspector options after). The test interpreter explicitly borrowed the app's Qt
installation via test-only PYTHONPATH; use a complete dedicated runtime for real
clients. The Inspector web UI and other methods were not tested.
Python 3.10/3.11, macOS/Linux desktop permissions/Keychain/Secret Service, real
desktop smoke tests and two user-selected AI clients remain unverified.
CI retains the original OS × Python matrix and adds SDK tests in a separate venv;
the remote matrix has not been run here. A pinned Windows Inspector CLI gate is
separate; without its configured test environment, only that optional test skips.
Existing SDK-free coverage is unchanged.
Source/runtime support is distinct from binary delivery: the current packager is
win64, not a native macOS/Linux installer. No version bump or release was made.

`scripts/benchmark_agent.py --mode off|on` prints raw offscreen microbenchmark data;
`tests/fixtures/mcp_benchmark_windows.json` records same-build off/on measurements.
The fixture has 10,000 synthetic clips, bounded IPC pages, 12 logical CPU cores,
50 query samples and 50 toggles. CPU normalization is process CPU/wall time/cores;
the measurement loop itself consumes CPU. IPC timings exclude MCP stdio/client
overhead. SDK is absent from the GUI in both modes. These measurements are NOT a
pre-change baseline, desktop latency result or proof of pipeline/RAM/VRAM <=5%
regression. Full media benchmarks and agreed budgets are outstanding release gates.

For rollback, disable/revoke, then wait for workers to finish/cancel safely before
using the existing source/package rollback workflow. Never downgrade while writing
files. MCP does not alter project/pack formats or remove projects/media/models/
settings; the new settings key is ignored by older versions. An actual previous-
version desktop rollback trial remains pending. Do not release until all security,
export/project compatibility, cross-platform, client and performance gates pass.

## 📄 License

This project is licensed under the MIT License — see the [LICENSE](LICENSE) file for details.
