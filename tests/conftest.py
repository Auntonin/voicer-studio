"""Shared pytest configuration and clean Qt shutdown across platforms."""
import gc
import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")


def pytest_sessionfinish(session, exitstatus):
    """Close remaining Qt top-level widgets and flush events before interpreter exit.

    Prevents PySide6 QObject double-deletion ('shared QObject was deleted directly')
    and atexit segfaults on Linux, macOS, and Windows when QApplication tears down.
    """
    try:
        from PySide6.QtCore import QEvent
        from PySide6.QtWidgets import QApplication
    except Exception:
        return

    app = QApplication.instance()
    if app is None:
        return

    for widget in list(app.topLevelWidgets()):
        try:
            widget.close()
            widget.deleteLater()
        except Exception:
            pass

    app.sendPostedEvents(None, QEvent.Type.DeferredDelete)
    app.processEvents()
    gc.collect()
    app.sendPostedEvents(None, QEvent.Type.DeferredDelete)
    app.processEvents()
    app.quit()
    app.processEvents()
