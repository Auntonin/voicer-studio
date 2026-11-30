"""GUI tests for the software update workflow in MainWindow and UpdateDialog."""

import os
import time
from pathlib import Path
from unittest.mock import MagicMock, patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest
from PySide6.QtCore import QTimer
from PySide6.QtWidgets import QApplication, QDialog, QMessageBox

from core.updater import UpdateInfo
from gui.main_window import MainWindow
from gui.update_dialog import UpdateDialog


def _make_update_info(version: str = "9.9.9") -> UpdateInfo:
    return UpdateInfo(
        version=version,
        tag_name=f"v{version}",
        name=f"Voicer Studio v{version}",
        body="## What's New\n- Test update release notes",
        published_at="2026-11-30T12:00:00Z",
        html_url=f"https://github.com/Auntonin/voicer-studio/releases/tag/v{version}",
        asset_name=f"VoicerStudio-v{version}-win64.zip",
        asset_url=f"https://github.com/Auntonin/voicer-studio/releases/download/v{version}/VoicerStudio-v{version}-win64.zip",
        asset_size=1024 * 1024,
        is_zip=True,
        sha256_url="",
    )


def _pump(app: QApplication, condition, timeout: float = 5.0) -> None:
    deadline = time.monotonic() + timeout
    while not condition() and time.monotonic() < deadline:
        app.processEvents()
        time.sleep(0.005)
    assert condition(), "Qt event loop deadline exceeded"


@pytest.fixture
def qapp() -> QApplication:
    return QApplication.instance() or QApplication([])


@pytest.fixture
def main_window(qapp: QApplication):
    with patch.object(MainWindow, "_load_settings", return_value={"check_updates_startup": False}), \
            patch("core.device_manager.device_manager.prewarm_async"):
        win = MainWindow()
    win._save_settings = MagicMock(return_value=True)
    yield win, qapp

    worker = getattr(win, "_update_worker", None)
    if worker is not None and worker.isRunning():
        worker.wait(2000)
    win._autosave_timer.stop()
    win._is_dirty = False
    win.close()
    win.deleteLater()
    qapp.processEvents()


@pytest.fixture
def make_update_dialog(qapp: QApplication):
    created: list[UpdateDialog] = []

    def _factory(update_info: UpdateInfo | None = None, is_up_to_date: bool = False) -> UpdateDialog:
        dlg = UpdateDialog(None, update_info=update_info, is_up_to_date=is_up_to_date)
        created.append(dlg)
        return dlg

    yield _factory

    for dlg in created:
        if dlg.isVisible():
            dlg.close()
        dlg.deleteLater()
    qapp.processEvents()


def _trigger_and_capture_modal_update_dialog(
    win: MainWindow,
    app: QApplication,
    trigger_fn,
    expected_version: str = "9.9.9",
) -> dict:
    """Triggers an update check on MainWindow and interacts with the modal UpdateDialog."""
    captured: dict = {}
    info = _make_update_info(expected_version)

    def _poll_modal():
        modal = app.activeModalWidget()
        if isinstance(modal, UpdateDialog) and modal.isVisible():
            captured["dialog"] = modal
            captured["is_up_to_date"] = modal.is_up_to_date
            captured["version"] = modal.update_info.version if modal.update_info else None
            modal.reject()
            modal.deleteLater()

    timer = QTimer()
    timer.setInterval(10)
    timer.timeout.connect(_poll_modal)
    timer.start()
    try:
        with patch("core.updater.check_for_updates", return_value=(True, info, None)) as mock_check:
            trigger_fn()
            _pump(app, lambda: "dialog" in captured, timeout=5.0)
            worker = getattr(win, "_update_worker", None)
            if worker is not None and worker.isRunning():
                worker.wait(2000)
            app.processEvents()
            mock_check.assert_called_once()
    finally:
        timer.stop()
        timer.deleteLater()
        app.processEvents()

    return captured


def test_mainwindow_check_updates_button_opens_update_dialog(main_window):
    win, app = main_window
    captured = _trigger_and_capture_modal_update_dialog(
        win, app, win._btn_check_updates.click
    )
    assert captured["is_up_to_date"] is False
    assert captured["version"] == "9.9.9"


def test_mainwindow_check_updates_menu_action_opens_update_dialog(main_window):
    win, app = main_window
    captured = _trigger_and_capture_modal_update_dialog(
        win, app, win._act_check_updates.trigger
    )
    assert captured["is_up_to_date"] is False
    assert captured["version"] == "9.9.9"


def test_update_dialog_cancel_confirmation_does_not_start_download(make_update_dialog, qapp):
    dlg = make_update_dialog(update_info=_make_update_info("9.9.9"), is_up_to_date=False)
    dlg.show()
    qapp.processEvents()

    with patch("gui.update_dialog.QMessageBox.question", return_value=QMessageBox.StandardButton.No) as mock_q, \
            patch("gui.update_dialog.UpdateDownloaderThread.start") as mock_start:
        dlg.btn_action.click()
        qapp.processEvents()

    mock_q.assert_called_once()
    mock_start.assert_not_called()
    assert dlg.btn_action.isEnabled()


def test_update_dialog_confirm_starts_downloader_thread(make_update_dialog, qapp):
    dlg = make_update_dialog(update_info=_make_update_info("9.9.9"), is_up_to_date=False)
    dlg.show()
    qapp.processEvents()

    with patch("gui.update_dialog.QMessageBox.question", return_value=QMessageBox.StandardButton.Yes) as mock_q, \
            patch("gui.update_dialog.UpdateDownloaderThread.start") as mock_start:
        dlg.btn_action.click()
        qapp.processEvents()

    mock_q.assert_called_once()
    mock_start.assert_called_once()
    assert not dlg.btn_action.isEnabled()


def test_update_dialog_download_finished_triggers_restart_on_yes(make_update_dialog, qapp, tmp_path):
    dlg = make_update_dialog(update_info=_make_update_info("9.9.9"), is_up_to_date=False)
    dlg.show()
    qapp.processEvents()

    downloaded_zip = tmp_path / "VoicerStudio-v9.9.9-win64.zip"
    downloaded_zip.write_bytes(b"fake-zip-payload")

    with patch("gui.update_dialog.QMessageBox.question", return_value=QMessageBox.StandardButton.Yes) as mock_q, \
            patch("gui.update_dialog.apply_update_and_restart", return_value=(True, "ok")) as mock_apply, \
            patch("gui.update_dialog.QApplication.quit") as mock_quit:
        dlg._on_download_finished(downloaded_zip, True)
        qapp.processEvents()

    mock_q.assert_called_once()
    mock_apply.assert_called_once_with(downloaded_file=downloaded_zip, is_zip=True)
    mock_quit.assert_called_once()


def test_update_dialog_up_to_date_close_button_accepts_dialog(make_update_dialog, qapp):
    dlg = make_update_dialog(update_info=None, is_up_to_date=True)
    dlg.show()
    qapp.processEvents()

    assert dlg.btn_close.isVisible()
    dlg.btn_close.click()
    qapp.processEvents()

    assert dlg.result() == QDialog.DialogCode.Accepted
    assert not dlg.isVisible()
