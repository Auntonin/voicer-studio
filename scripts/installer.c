/*
 * scripts/installer.c
 * ===================
 * Native Windows GUI Installer & Uninstaller for Voicer Studio.
 *
 * Features:
 * 1. 100% Native Windows GUI (Subsystem: Windows, zero console window).
 * 2. Adobe Studio Dark Grey palette with dark title bar (DwmSetWindowAttribute).
 * 3. User-space default install (%LOCALAPPDATA%\Programs\Voicer Studio) requiring no UAC.
 * 4. 3-page wizard: Setup Options -> Installing (RCDATA ZIP extraction) -> Finish.
 * 5. Creates Desktop & Start Menu .lnk shortcuts via COM IShellLinkW.
 * 6. Registers Add/Remove Programs entry in HKCU and copies Uninstall.exe.
 * 7. Supports --uninstall mode for clean removal.
 */

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <objbase.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <process.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

#ifndef APP_VERSION_W
#define APP_VERSION_W L"1.1.3"
#endif

#define IDR_PAYLOAD_ZIP     101

// Adobe Studio Dark Grey Palette
#define COLOR_BG_PRIMARY    RGB(37, 37, 37)     // #252525
#define COLOR_BG_PANEL      RGB(45, 45, 45)     // #2D2D2D
#define COLOR_BG_INPUT      RGB(30, 30, 30)     // #1E1E1E
#define COLOR_BG_HOVER      RGB(58, 58, 58)     // #3A3A3A
#define COLOR_BORDER        RGB(66, 66, 66)     // #424242
#define COLOR_ACCENT_BLUE   RGB(20, 115, 230)   // #1473E6
#define COLOR_ACCENT_BLUE_H RGB(32, 130, 245)   // Hover blue
#define COLOR_ACCENT_GREEN  RGB(34, 160, 91)    // #22A05B
#define COLOR_TEXT_PRIMARY  RGB(240, 240, 240)  // #F0F0F0
#define COLOR_TEXT_MUTED    RGB(160, 160, 160)  // #A0A0A0
#define COLOR_STATUS_ERR    RGB(224, 93, 93)    // #E05D5D

// Custom Window Messages
#define WM_APP_PROGRESS     (WM_APP + 101)
#define WM_APP_DONE         (WM_APP + 102)
#define WM_APP_ERROR        (WM_APP + 103)

// Control IDs
#define IDC_EDIT_PATH       1001
#define IDC_BTN_BROWSE      1002
#define IDC_CHK_DESKTOP     1003
#define IDC_CHK_STARTMENU   1004
#define IDC_BTN_INSTALL     1005
#define IDC_BTN_CANCEL      1006
#define IDC_CHK_LAUNCH      1007
#define IDC_BTN_FINISH      1008

#define WIN_WIDTH           560
#define WIN_HEIGHT          390

#define UNINSTALL_REG_KEY   L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\VoicerStudio"

typedef enum {
    PAGE_SETUP = 0,
    PAGE_INSTALLING = 1,
    PAGE_FINISH = 2
} WizardPage;

typedef struct {
    HWND hwnd;
    HINSTANCE hInstance;
    WizardPage currentPage;

    // Controls
    HWND hEditPath;
    HWND hBtnBrowse;
    HWND hChkDesktop;
    HWND hChkStartMenu;
    HWND hBtnInstall;
    HWND hBtnCancel;
    HWND hChkLaunch;
    HWND hBtnFinish;

    // Brushes & Fonts
    HBRUSH brBgPrimary;
    HBRUSH brBgInput;
    HFONT fontTitle;
    HFONT fontSub;
    HFONT fontBody;
    HFONT fontBold;
    HFONT fontSmall;

    // Options
    wchar_t installDir[MAX_PATH];
    bool createDesktopShortcut;
    bool createStartMenuShortcut;
    bool launchOnFinish;

    // Install Progress State
    int progressPct;
    wchar_t statusText[512];
    bool isError;
    wchar_t errorMsg[1024];
    bool isInstalling;
    HANDLE hWorkerThread;
} InstallerState;

static InstallerState g_State;

// ── Utility Helpers ──────────────────────────────────────────────────────────

static bool FileExistsW(const wchar_t *path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

static bool DirExistsW(const wchar_t *path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY));
}

static void CreateDirRecursiveW(const wchar_t *path) {
    wchar_t temp[MAX_PATH];
    lstrcpynW(temp, path, MAX_PATH);
    size_t len = wcslen(temp);
    if (len == 0) return;
    if (temp[len - 1] == L'\\' || temp[len - 1] == L'/') {
        temp[len - 1] = L'\0';
    }
    for (wchar_t *p = temp + 3; *p; p++) {
        if (*p == L'\\' || *p == L'/') {
            wchar_t saved = *p;
            *p = L'\0';
            CreateDirectoryW(temp, NULL);
            *p = saved;
        }
    }
    CreateDirectoryW(temp, NULL);
}

static void TrimTrailingSlashW(wchar_t *path) {
    size_t len = wcslen(path);
    while (len > 3 && (path[len - 1] == L'\\' || path[len - 1] == L'/')) {
        path[--len] = L'\0';
    }
}

static void PostProgress(int pct, const wchar_t *status) {
    g_State.progressPct = pct;
    if (status) {
        lstrcpynW(g_State.statusText, status, 512);
    }
    if (g_State.hwnd) {
        PostMessageW(g_State.hwnd, WM_APP_PROGRESS, 0, 0);
    }
}

static void PostError(const wchar_t *err) {
    g_State.isError = true;
    g_State.isInstalling = false;
    if (err) {
        lstrcpynW(g_State.errorMsg, err, 1024);
    }
    if (g_State.hwnd) {
        PostMessageW(g_State.hwnd, WM_APP_ERROR, 0, 0);
    }
}

static bool RunHiddenCommandW(const wchar_t *cmdLine, DWORD *outExitCode) {
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    ZeroMemory(&pi, sizeof(pi));

    wchar_t mutableCmd[2048];
    lstrcpynW(mutableCmd, cmdLine, 2048);

    if (!CreateProcessW(NULL, mutableCmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        return false;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    if (outExitCode) *outExitCode = exitCode;

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return true;
}

// ── COM Shortcut Creation ────────────────────────────────────────────────────

static bool CreateShortcutW(const wchar_t *shortcutPath, const wchar_t *targetPath,
                            const wchar_t *workDir, const wchar_t *iconPath,
                            const wchar_t *description) {
    IShellLinkW *psl = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IShellLinkW, (LPVOID *)&psl);
    if (FAILED(hr) || !psl) return false;

    psl->lpVtbl->SetPath(psl, targetPath);
    if (workDir && workDir[0]) {
        psl->lpVtbl->SetWorkingDirectory(psl, workDir);
    }
    if (iconPath && iconPath[0]) {
        psl->lpVtbl->SetIconLocation(psl, iconPath, 0);
    }
    if (description && description[0]) {
        psl->lpVtbl->SetDescription(psl, description);
    }

    IPersistFile *ppf = NULL;
    hr = psl->lpVtbl->QueryInterface(psl, &IID_IPersistFile, (LPVOID *)&ppf);
    bool ok = false;
    if (SUCCEEDED(hr) && ppf) {
        hr = ppf->lpVtbl->Save(ppf, shortcutPath, TRUE);
        ok = SUCCEEDED(hr);
        ppf->lpVtbl->Release(ppf);
    }
    psl->lpVtbl->Release(psl);
    return ok;
}

static void GetShortcutPaths(wchar_t *desktopLnk, wchar_t *startMenuDir, wchar_t *startMenuLnk) {
    wchar_t base[MAX_PATH];
    if (desktopLnk) {
        desktopLnk[0] = L'\0';
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, base))) {
            _snwprintf(desktopLnk, MAX_PATH, L"%s\\Voicer Studio.lnk", base);
        }
    }
    if (startMenuDir && startMenuLnk) {
        startMenuDir[0] = L'\0';
        startMenuLnk[0] = L'\0';
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, 0, base))) {
            _snwprintf(startMenuDir, MAX_PATH, L"%s\\Voicer Studio", base);
            _snwprintf(startMenuLnk, MAX_PATH, L"%s\\Voicer Studio\\Voicer Studio.lnk", base);
        }
    }
}

// ── Registry Registration ────────────────────────────────────────────────────

static bool RegisterUninstallEntry(const wchar_t *installDir, const wchar_t *uninstallExe, const wchar_t *iconPath) {
    HKEY hKey = NULL;
    LONG res = RegCreateKeyExW(
        HKEY_CURRENT_USER, UNINSTALL_REG_KEY, 0, NULL,
        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL
    );
    if (res != ERROR_SUCCESS) return false;

    wchar_t uninstallCmd[MAX_PATH + 32];
    _snwprintf(uninstallCmd, MAX_PATH + 32, L"\"%s\" --uninstall", uninstallExe);

    const wchar_t *appName = L"Voicer Studio";
    const wchar_t *appVer = APP_VERSION_W;
    const wchar_t *publisher = L"Voicer Studio";

    RegSetValueExW(hKey, L"DisplayName", 0, REG_SZ, (const BYTE *)appName, (DWORD)((wcslen(appName) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hKey, L"DisplayVersion", 0, REG_SZ, (const BYTE *)appVer, (DWORD)((wcslen(appVer) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hKey, L"Publisher", 0, REG_SZ, (const BYTE *)publisher, (DWORD)((wcslen(publisher) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hKey, L"InstallLocation", 0, REG_SZ, (const BYTE *)installDir, (DWORD)((wcslen(installDir) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hKey, L"DisplayIcon", 0, REG_SZ, (const BYTE *)iconPath, (DWORD)((wcslen(iconPath) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hKey, L"UninstallString", 0, REG_SZ, (const BYTE *)uninstallCmd, (DWORD)((wcslen(uninstallCmd) + 1) * sizeof(wchar_t)));

    DWORD one = 1;
    RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD, (const BYTE *)&one, sizeof(one));
    RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD, (const BYTE *)&one, sizeof(one));

    RegCloseKey(hKey);
    return true;
}

// ── Install Worker Thread ────────────────────────────────────────────────────

static unsigned __stdcall InstallWorkerThread(void *arg) {
    (void)arg;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    wchar_t tempDir[MAX_PATH];
    wchar_t tempZip[MAX_PATH];
    tempZip[0] = L'\0';

    PostProgress(5, L"Preparing installation payload...");

    HRSRC hRes = FindResourceW(g_State.hInstance, MAKEINTRESOURCEW(IDR_PAYLOAD_ZIP), RT_RCDATA);
    if (!hRes) {
        PostError(L"Embedded installation payload (IDR_PAYLOAD_ZIP) was not found.");
        CoUninitialize();
        return 1;
    }

    DWORD resSize = SizeofResource(g_State.hInstance, hRes);
    HGLOBAL hResData = LoadResource(g_State.hInstance, hRes);
    const void *pResBytes = hResData ? LockResource(hResData) : NULL;
    if (!pResBytes || resSize == 0) {
        PostError(L"Failed to load embedded installation payload.");
        CoUninitialize();
        return 1;
    }

    if (!GetTempPathW(MAX_PATH, tempDir)) {
        PostError(L"Failed to resolve temporary directory.");
        CoUninitialize();
        return 1;
    }
    _snwprintf(tempZip, MAX_PATH, L"%sVoicerStudio_payload_%lu.zip", tempDir, GetCurrentProcessId());

    PostProgress(15, L"Writing temporary archive...");
    HANDLE hFile = CreateFileW(tempZip, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        PostError(L"Failed to create temporary archive file.");
        CoUninitialize();
        return 1;
    }

    const BYTE *ptr = (const BYTE *)pResBytes;
    DWORD remaining = resSize;
    DWORD chunk = 1024 * 1024;
    while (remaining > 0) {
        DWORD toWrite = remaining > chunk ? chunk : remaining;
        DWORD written = 0;
        if (!WriteFile(hFile, ptr, toWrite, &written, NULL) || written != toWrite) {
            CloseHandle(hFile);
            DeleteFileW(tempZip);
            PostError(L"Failed while writing temporary archive to disk.");
            CoUninitialize();
            return 1;
        }
        ptr += written;
        remaining -= written;
    }
    CloseHandle(hFile);

    PostProgress(30, L"Creating destination directory...");
    CreateDirRecursiveW(g_State.installDir);
    if (!DirExistsW(g_State.installDir)) {
        DeleteFileW(tempZip);
        PostError(L"Could not create the selected installation directory.");
        CoUninitialize();
        return 1;
    }

    PostProgress(45, L"Extracting Voicer Studio files...");
    wchar_t tarCmd[2048];
    _snwprintf(tarCmd, 2048, L"tar.exe -xf \"%s\" --strip-components=1 -C \"%s\"", tempZip, g_State.installDir);

    DWORD tarExit = 1;
    if (!RunHiddenCommandW(tarCmd, &tarExit) || tarExit != 0) {
        // Fallback: try without --strip-components=1 in case archive has no top-level folder
        _snwprintf(tarCmd, 2048, L"tar.exe -xf \"%s\" -C \"%s\"", tempZip, g_State.installDir);
        if (!RunHiddenCommandW(tarCmd, &tarExit) || tarExit != 0) {
            DeleteFileW(tempZip);
            PostError(L"Failed to extract files using Windows tar.exe.");
            CoUninitialize();
            return 1;
        }
    }

    DeleteFileW(tempZip);

    PostProgress(78, L"Verifying extracted application...");
    wchar_t targetExe[MAX_PATH];
    _snwprintf(targetExe, MAX_PATH, L"%s\\VoicerStudio.exe", g_State.installDir);
    if (!FileExistsW(targetExe)) {
        // Check if archive extracted without stripping top-level folder (if fallback ran)
        PostError(L"Extraction completed, but VoicerStudio.exe was not found in the install folder.");
        CoUninitialize();
        return 1;
    }

    wchar_t iconPath[MAX_PATH];
    _snwprintf(iconPath, MAX_PATH, L"%s\\assets\\app_icon.ico", g_State.installDir);
    if (!FileExistsW(iconPath)) {
        lstrcpynW(iconPath, targetExe, MAX_PATH);
    }

    PostProgress(86, L"Installing uninstaller...");
    wchar_t selfExe[MAX_PATH];
    wchar_t uninstallExe[MAX_PATH];
    if (GetModuleFileNameW(NULL, selfExe, MAX_PATH)) {
        _snwprintf(uninstallExe, MAX_PATH, L"%s\\Uninstall.exe", g_State.installDir);
        CopyFileW(selfExe, uninstallExe, FALSE);
    }

    PostProgress(92, L"Creating shortcuts and registering application...");
    wchar_t desktopLnk[MAX_PATH];
    wchar_t startMenuDir[MAX_PATH];
    wchar_t startMenuLnk[MAX_PATH];
    GetShortcutPaths(desktopLnk, startMenuDir, startMenuLnk);

    if (g_State.createDesktopShortcut && desktopLnk[0]) {
        CreateShortcutW(desktopLnk, targetExe, g_State.installDir, iconPath, L"Voicer Studio");
    }
    if (g_State.createStartMenuShortcut && startMenuLnk[0]) {
        CreateDirRecursiveW(startMenuDir);
        CreateShortcutW(startMenuLnk, targetExe, g_State.installDir, iconPath, L"Voicer Studio");
    }

    RegisterUninstallEntry(g_State.installDir, uninstallExe, iconPath);

    PostProgress(100, L"Installation complete.");
    g_State.isInstalling = false;
    PostMessageW(g_State.hwnd, WM_APP_DONE, 0, 0);

    CoUninitialize();
    return 0;
}

// ── Uninstaller Mode ─────────────────────────────────────────────────────────

static int RunUninstallMode(void) {
    int choice = MessageBoxW(
        NULL,
        L"Are you sure you want to uninstall Voicer Studio and remove all installed files?",
        L"Voicer Studio Uninstall",
        MB_YESNO | MB_ICONQUESTION
    );
    if (choice != IDYES) {
        return 0;
    }

    wchar_t installDir[MAX_PATH];
    installDir[0] = L'\0';

    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, UNINSTALL_REG_KEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type = 0;
        DWORD size = sizeof(installDir);
        RegQueryValueExW(hKey, L"InstallLocation", NULL, &type, (LPBYTE)installDir, &size);
        RegCloseKey(hKey);
    }

    wchar_t selfExe[MAX_PATH];
    wchar_t selfDir[MAX_PATH];
    GetModuleFileNameW(NULL, selfExe, MAX_PATH);
    lstrcpynW(selfDir, selfExe, MAX_PATH);
    wchar_t *slash = wcsrchr(selfDir, L'\\');
    if (slash) *slash = L'\0';

    if (!installDir[0]) {
        lstrcpynW(installDir, selfDir, MAX_PATH);
    }
    TrimTrailingSlashW(installDir);

    // Remove shortcuts
    wchar_t desktopLnk[MAX_PATH];
    wchar_t startMenuDir[MAX_PATH];
    wchar_t startMenuLnk[MAX_PATH];
    GetShortcutPaths(desktopLnk, startMenuDir, startMenuLnk);

    if (desktopLnk[0] && FileExistsW(desktopLnk)) {
        DeleteFileW(desktopLnk);
    }
    if (startMenuLnk[0] && FileExistsW(startMenuLnk)) {
        DeleteFileW(startMenuLnk);
    }
    if (startMenuDir[0] && DirExistsW(startMenuDir)) {
        RemoveDirectoryW(startMenuDir);
    }

    // Remove Registry Entry
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL_REG_KEY);

    // Spawn delayed rmdir if installDir exists
    if (installDir[0] && DirExistsW(installDir)) {
        wchar_t cmd[2048];
        _snwprintf(
            cmd, 2048,
            L"cmd.exe /c ping -n 2 127.0.0.1 >nul & rmdir /s /q \"%s\"",
            installDir
        );
        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        ZeroMemory(&pi, sizeof(pi));
        if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, NULL, NULL, &si, &pi)) {
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        }
    }

    MessageBoxW(NULL, L"Voicer Studio has been uninstalled.", L"Voicer Studio Uninstall", MB_OK | MB_ICONINFORMATION);
    return 0;
}

// ── UI Page Visibility & Layout ──────────────────────────────────────────────

static void SetPage(WizardPage page) {
    g_State.currentPage = page;

    BOOL showSetup = (page == PAGE_SETUP) ? SW_SHOW : SW_HIDE;
    BOOL showInstalling = (page == PAGE_INSTALLING) ? SW_SHOW : SW_HIDE;
    BOOL showFinish = (page == PAGE_FINISH) ? SW_SHOW : SW_HIDE;

    ShowWindow(g_State.hEditPath, showSetup);
    ShowWindow(g_State.hBtnBrowse, showSetup);
    ShowWindow(g_State.hChkDesktop, showSetup);
    ShowWindow(g_State.hChkStartMenu, showSetup);
    ShowWindow(g_State.hBtnInstall, showSetup);

    ShowWindow(g_State.hBtnCancel, (page == PAGE_FINISH) ? SW_HIDE : SW_SHOW);
    EnableWindow(g_State.hBtnCancel, (page != PAGE_INSTALLING) || g_State.isError);
    (void)showInstalling;

    ShowWindow(g_State.hChkLaunch, showFinish);
    ShowWindow(g_State.hBtnFinish, showFinish);

    InvalidateRect(g_State.hwnd, NULL, TRUE);
}

static void BrowseInstallFolder(HWND hwnd) {
    BROWSEINFOW bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.hwndOwner = hwnd;
    bi.lpszTitle = L"Select installation folder for Voicer Studio:";
    bi.ulFlags = BIF_NEWDIALOGSTYLE | BIF_RETURNONLYFSDIRS;

    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t selected[MAX_PATH];
        if (SHGetPathFromIDListW(pidl, selected)) {
            TrimTrailingSlashW(selected);
            // Append "\Voicer Studio" if user didn't pick a folder already named Voicer Studio
            const wchar_t *baseName = wcsrchr(selected, L'\\');
            if (!baseName || _wcsicmp(baseName + 1, L"Voicer Studio") != 0) {
                wchar_t combined[MAX_PATH];
                _snwprintf(combined, MAX_PATH, L"%s\\Voicer Studio", selected);
                SetWindowTextW(g_State.hEditPath, combined);
            } else {
                SetWindowTextW(g_State.hEditPath, selected);
            }
        }
        CoTaskMemFree(pidl);
    }
}

// ── Custom Owner-Draw Controls ───────────────────────────────────────────────

static void DrawStudioButton(const DRAWITEMSTRUCT *dis, bool isPrimary) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;

    COLORREF bg = isPrimary ? COLOR_ACCENT_BLUE : COLOR_BG_PANEL;
    if (disabled) {
        bg = COLOR_BG_INPUT;
    } else if (pressed) {
        bg = isPrimary ? RGB(16, 95, 195) : COLOR_BG_HOVER;
    }

    HBRUSH hBr = CreateSolidBrush(bg);
    FillRect(hdc, &rc, hBr);
    DeleteObject(hBr);

    COLORREF borderColor = isPrimary ? COLOR_ACCENT_BLUE : COLOR_BORDER;
    if (disabled) borderColor = COLOR_BORDER;

    HPEN hPen = CreatePen(PS_SOLID, 1, borderColor);
    HPEN oldPen = (HPEN)SelectObject(hdc, hPen);
    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);

    wchar_t text[128];
    GetWindowTextW(dis->hwndItem, text, 128);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, disabled ? COLOR_TEXT_MUTED : COLOR_TEXT_PRIMARY);
    HFONT oldFont = (HFONT)SelectObject(hdc, isPrimary ? g_State.fontBold : g_State.fontBody);
    DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldFont);
}

static void DrawStudioCheckbox(const DRAWITEMSTRUCT *dis, bool checked) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;

    HBRUSH hBg = CreateSolidBrush(COLOR_BG_PRIMARY);
    FillRect(hdc, &rc, hBg);
    DeleteObject(hBg);

    int boxSize = 16;
    int boxTop = (rc.bottom - rc.top - boxSize) / 2;
    RECT rcBox = { rc.left, boxTop, rc.left + boxSize, boxTop + boxSize };

    HBRUSH hBoxBr = CreateSolidBrush(checked ? COLOR_ACCENT_BLUE : COLOR_BG_INPUT);
    FillRect(hdc, &rcBox, hBoxBr);
    DeleteObject(hBoxBr);

    HPEN hPen = CreatePen(PS_SOLID, 1, checked ? COLOR_ACCENT_BLUE : COLOR_BORDER);
    HPEN oldPen = (HPEN)SelectObject(hdc, hPen);
    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rcBox.left, rcBox.top, rcBox.right, rcBox.bottom);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);

    if (checked) {
        HPEN hCheck = CreatePen(PS_SOLID, 2, COLOR_TEXT_PRIMARY);
        HPEN oldCheck = (HPEN)SelectObject(hdc, hCheck);
        MoveToEx(hdc, rcBox.left + 3, rcBox.top + 8, NULL);
        LineTo(hdc, rcBox.left + 7, rcBox.top + 12);
        LineTo(hdc, rcBox.left + 13, rcBox.top + 4);
        SelectObject(hdc, oldCheck);
        DeleteObject(hCheck);
    }

    wchar_t text[128];
    GetWindowTextW(dis->hwndItem, text, 128);
    RECT rcText = { rc.left + boxSize + 10, rc.top, rc.right, rc.bottom };

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, COLOR_TEXT_PRIMARY);
    HFONT oldFont = (HFONT)SelectObject(hdc, g_State.fontBody);
    DrawTextW(hdc, text, -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldFont);
}

// ── Window Procedure ─────────────────────────────────────────────────────────

static LRESULT CALLBACK InstallerWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
        case WM_CREATE: {
            BOOL darkMode = TRUE;
            if (FAILED(DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode)))) {
                DwmSetWindowAttribute(hwnd, 19, &darkMode, sizeof(darkMode));
            }

            g_State.brBgPrimary = CreateSolidBrush(COLOR_BG_PRIMARY);
            g_State.brBgInput = CreateSolidBrush(COLOR_BG_INPUT);

            g_State.fontTitle = CreateFontW(22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            g_State.fontSub   = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            g_State.fontBody  = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            g_State.fontBold  = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            g_State.fontSmall = CreateFontW(13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = rc.right;
            int h = rc.bottom;

            // Page 1 Controls
            g_State.hEditPath = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", g_State.installDir,
                WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL,
                30, 134, w - 165, 28,
                hwnd, (HMENU)IDC_EDIT_PATH, g_State.hInstance, NULL
            );
            SendMessageW(g_State.hEditPath, WM_SETFONT, (WPARAM)g_State.fontBody, TRUE);

            g_State.hBtnBrowse = CreateWindowW(
                L"BUTTON", L"Browse...",
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                w - 125, 133, 95, 30,
                hwnd, (HMENU)IDC_BTN_BROWSE, g_State.hInstance, NULL
            );

            g_State.hChkDesktop = CreateWindowW(
                L"BUTTON", L"Create Desktop Shortcut",
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                30, 184, 300, 26,
                hwnd, (HMENU)IDC_CHK_DESKTOP, g_State.hInstance, NULL
            );

            g_State.hChkStartMenu = CreateWindowW(
                L"BUTTON", L"Create Start Menu Shortcut",
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                30, 218, 300, 26,
                hwnd, (HMENU)IDC_CHK_STARTMENU, g_State.hInstance, NULL
            );

            g_State.hBtnInstall = CreateWindowW(
                L"BUTTON", L"Install",
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                w - 245, h - 54, 105, 34,
                hwnd, (HMENU)IDC_BTN_INSTALL, g_State.hInstance, NULL
            );

            g_State.hBtnCancel = CreateWindowW(
                L"BUTTON", L"Cancel",
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                w - 130, h - 54, 100, 34,
                hwnd, (HMENU)IDC_BTN_CANCEL, g_State.hInstance, NULL
            );

            // Page 3 Controls
            g_State.hChkLaunch = CreateWindowW(
                L"BUTTON", L"Launch Voicer Studio",
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                30, 185, 260, 26,
                hwnd, (HMENU)IDC_CHK_LAUNCH, g_State.hInstance, NULL
            );

            g_State.hBtnFinish = CreateWindowW(
                L"BUTTON", L"Finish",
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                w - 135, h - 54, 105, 34,
                hwnd, (HMENU)IDC_BTN_FINISH, g_State.hInstance, NULL
            );

            SetPage(PAGE_SETUP);
            return 0;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdcEdit = (HDC)wParam;
            SetTextColor(hdcEdit, COLOR_TEXT_PRIMARY);
            SetBkColor(hdcEdit, COLOR_BG_INPUT);
            return (LRESULT)g_State.brBgInput;
        }

        case WM_DRAWITEM: {
            const DRAWITEMSTRUCT *dis = (const DRAWITEMSTRUCT *)lParam;
            if (!dis) break;
            switch (dis->CtlID) {
                case IDC_BTN_INSTALL:
                case IDC_BTN_FINISH:
                    DrawStudioButton(dis, true);
                    return TRUE;
                case IDC_BTN_BROWSE:
                case IDC_BTN_CANCEL:
                    DrawStudioButton(dis, false);
                    return TRUE;
                case IDC_CHK_DESKTOP:
                    DrawStudioCheckbox(dis, g_State.createDesktopShortcut);
                    return TRUE;
                case IDC_CHK_STARTMENU:
                    DrawStudioCheckbox(dis, g_State.createStartMenuShortcut);
                    return TRUE;
                case IDC_CHK_LAUNCH:
                    DrawStudioCheckbox(dis, g_State.launchOnFinish);
                    return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int wmId = LOWORD(wParam);
            if (wmId == IDC_BTN_BROWSE) {
                BrowseInstallFolder(hwnd);
            } else if (wmId == IDC_CHK_DESKTOP) {
                g_State.createDesktopShortcut = !g_State.createDesktopShortcut;
                InvalidateRect(g_State.hChkDesktop, NULL, FALSE);
            } else if (wmId == IDC_CHK_STARTMENU) {
                g_State.createStartMenuShortcut = !g_State.createStartMenuShortcut;
                InvalidateRect(g_State.hChkStartMenu, NULL, FALSE);
            } else if (wmId == IDC_CHK_LAUNCH) {
                g_State.launchOnFinish = !g_State.launchOnFinish;
                InvalidateRect(g_State.hChkLaunch, NULL, FALSE);
            } else if (wmId == IDC_BTN_INSTALL) {
                GetWindowTextW(g_State.hEditPath, g_State.installDir, MAX_PATH);
                TrimTrailingSlashW(g_State.installDir);
                if (wcslen(g_State.installDir) < 3) {
                    MessageBoxW(hwnd, L"Please enter a valid installation directory.", L"Voicer Studio Setup", MB_OK | MB_ICONWARNING);
                    return 0;
                }
                g_State.isError = false;
                g_State.isInstalling = true;
                g_State.progressPct = 0;
                lstrcpynW(g_State.statusText, L"Starting installation...", 512);
                SetPage(PAGE_INSTALLING);
                g_State.hWorkerThread = (HANDLE)_beginthreadex(NULL, 0, InstallWorkerThread, NULL, 0, NULL);
            } else if (wmId == IDC_BTN_CANCEL) {
                if (g_State.currentPage == PAGE_INSTALLING && !g_State.isError) {
                    return 0;
                }
                PostQuitMessage(0);
            } else if (wmId == IDC_BTN_FINISH) {
                if (g_State.launchOnFinish) {
                    wchar_t targetExe[MAX_PATH];
                    _snwprintf(targetExe, MAX_PATH, L"%s\\VoicerStudio.exe", g_State.installDir);
                    if (FileExistsW(targetExe)) {
                        ShellExecuteW(NULL, L"open", targetExe, NULL, g_State.installDir, SW_SHOWNORMAL);
                    }
                }
                PostQuitMessage(0);
            }
            return 0;
        }

        case WM_APP_PROGRESS: {
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_APP_DONE: {
            SetPage(PAGE_FINISH);
            return 0;
        }

        case WM_APP_ERROR: {
            SetWindowTextW(g_State.hBtnCancel, L"Close");
            EnableWindow(g_State.hBtnCancel, TRUE);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);

            RECT rc;
            GetClientRect(hwnd, &rc);
            HDC memDC = CreateCompatibleDC(hdc);
            HBITMAP memBM = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP oldBM = (HBITMAP)SelectObject(memDC, memBM);

            // Background
            FillRect(memDC, &rc, g_State.brBgPrimary);

            // Header Panel
            RECT rcHeader = { 0, 0, rc.right, 78 };
            HBRUSH brPanel = CreateSolidBrush(COLOR_BG_PANEL);
            FillRect(memDC, &rcHeader, brPanel);
            DeleteObject(brPanel);

            // Borders (header bottom & footer top)
            HPEN penBorder = CreatePen(PS_SOLID, 1, COLOR_BORDER);
            HPEN oldPen = (HPEN)SelectObject(memDC, penBorder);
            MoveToEx(memDC, 0, 78, NULL);
            LineTo(memDC, rc.right, 78);
            MoveToEx(memDC, 0, rc.bottom - 72, NULL);
            LineTo(memDC, rc.right, rc.bottom - 72);
            SelectObject(memDC, oldPen);
            DeleteObject(penBorder);

            // App Icon
            HICON hIcon = (HICON)LoadImageW(g_State.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, 42, 42, LR_DEFAULTCOLOR);
            if (hIcon) {
                DrawIconEx(memDC, 24, 18, hIcon, 42, 42, 0, NULL, DI_NORMAL);
                DestroyIcon(hIcon);
            }

            SetBkMode(memDC, TRANSPARENT);
            HFONT oldFont = (HFONT)SelectObject(memDC, g_State.fontTitle);
            SetTextColor(memDC, COLOR_TEXT_PRIMARY);
            RECT rcTitle = { 80, 15, rc.right - 24, 41 };
            DrawTextW(memDC, L"Voicer Studio Setup", -1, &rcTitle, DT_SINGLELINE | DT_LEFT);

            SelectObject(memDC, g_State.fontSub);
            SetTextColor(memDC, COLOR_TEXT_MUTED);
            wchar_t subText[128];
            _snwprintf(subText, 128, L"Version %s  |  Offline Dialogue Extractor & Vocal Separation", APP_VERSION_W);
            RECT rcSub = { 80, 42, rc.right - 24, 64 };
            DrawTextW(memDC, subText, -1, &rcSub, DT_SINGLELINE | DT_LEFT);

            // Page-specific content
            if (g_State.currentPage == PAGE_SETUP) {
                SelectObject(memDC, g_State.fontBold);
                SetTextColor(memDC, COLOR_TEXT_PRIMARY);
                RECT rcLbl = { 30, 106, rc.right - 30, 128 };
                DrawTextW(memDC, L"Install Location", -1, &rcLbl, DT_SINGLELINE | DT_LEFT);

                SelectObject(memDC, g_State.fontSmall);
                SetTextColor(memDC, COLOR_TEXT_MUTED);
                RECT rcHint = { 30, 260, rc.right - 30, 290 };
                DrawTextW(memDC, L"Installs in your user profile directory (no administrator privileges required).",
                          -1, &rcHint, DT_WORDBREAK | DT_LEFT);
            } else if (g_State.currentPage == PAGE_INSTALLING) {
                SelectObject(memDC, g_State.fontBold);
                if (g_State.isError) {
                    SetTextColor(memDC, COLOR_STATUS_ERR);
                    RECT rcStage = { 30, 110, rc.right - 30, 136 };
                    DrawTextW(memDC, L"Installation Failed", -1, &rcStage, DT_SINGLELINE | DT_LEFT);
                } else {
                    SetTextColor(memDC, COLOR_TEXT_PRIMARY);
                    RECT rcStage = { 30, 110, rc.right - 100, 136 };
                    DrawTextW(memDC, L"Installing Voicer Studio...", -1, &rcStage, DT_SINGLELINE | DT_LEFT);

                    wchar_t pctBuf[32];
                    _snwprintf(pctBuf, 32, L"%d%%", g_State.progressPct);
                    RECT rcPct = { rc.right - 90, 110, rc.right - 30, 136 };
                    DrawTextW(memDC, pctBuf, -1, &rcPct, DT_SINGLELINE | DT_RIGHT);
                }

                // Progress bar
                int pbX = 30, pbY = 148, pbW = rc.right - 60, pbH = 12;
                RECT rcTrack = { pbX, pbY, pbX + pbW, pbY + pbH };
                FillRect(memDC, &rcTrack, g_State.brBgInput);

                HPEN penPb = CreatePen(PS_SOLID, 1, COLOR_BORDER);
                HPEN oldPbPen = (HPEN)SelectObject(memDC, penPb);
                HBRUSH oldPbBr = (HBRUSH)SelectObject(memDC, GetStockObject(NULL_BRUSH));
                Rectangle(memDC, pbX, pbY, pbX + pbW, pbY + pbH);
                SelectObject(memDC, oldPbBr);
                SelectObject(memDC, oldPbPen);
                DeleteObject(penPb);

                if (!g_State.isError && g_State.progressPct > 0) {
                    int fillW = ((pbW - 2) * g_State.progressPct) / 100;
                    if (fillW > 0) {
                        RECT rcFill = { pbX + 1, pbY + 1, pbX + 1 + fillW, pbY + pbH - 1 };
                        HBRUSH brFill = CreateSolidBrush(COLOR_ACCENT_BLUE);
                        FillRect(memDC, &rcFill, brFill);
                        DeleteObject(brFill);
                    }
                }

                SelectObject(memDC, g_State.fontBody);
                if (g_State.isError) {
                    SetTextColor(memDC, COLOR_STATUS_ERR);
                    RECT rcErr = { 30, 176, rc.right - 30, rc.bottom - 84 };
                    DrawTextW(memDC, g_State.errorMsg, -1, &rcErr, DT_WORDBREAK | DT_LEFT);
                } else {
                    SetTextColor(memDC, COLOR_TEXT_MUTED);
                    RECT rcStat = { 30, 176, rc.right - 30, rc.bottom - 84 };
                    DrawTextW(memDC, g_State.statusText, -1, &rcStat, DT_WORDBREAK | DT_LEFT);
                }
            } else if (g_State.currentPage == PAGE_FINISH) {
                SelectObject(memDC, g_State.fontTitle);
                SetTextColor(memDC, COLOR_ACCENT_GREEN);
                RECT rcDone = { 30, 108, rc.right - 30, 138 };
                DrawTextW(memDC, L"Installation Complete", -1, &rcDone, DT_SINGLELINE | DT_LEFT);

                SelectObject(memDC, g_State.fontBody);
                SetTextColor(memDC, COLOR_TEXT_MUTED);
                wchar_t msg[MAX_PATH + 128];
                _snwprintf(msg, MAX_PATH + 128, L"Voicer Studio %s has been installed to:\n%s", APP_VERSION_W, g_State.installDir);
                RECT rcMsg = { 30, 142, rc.right - 30, 180 };
                DrawTextW(memDC, msg, -1, &rcMsg, DT_WORDBREAK | DT_LEFT);
            }

            SelectObject(memDC, oldFont);
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, oldBM);
            DeleteObject(memBM);
            DeleteDC(memDC);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CLOSE: {
            if (g_State.currentPage == PAGE_INSTALLING && !g_State.isError) {
                return 0;
            }
            DestroyWindow(hwnd);
            return 0;
        }

        case WM_DESTROY: {
            if (g_State.brBgPrimary) DeleteObject(g_State.brBgPrimary);
            if (g_State.brBgInput) DeleteObject(g_State.brBgInput);
            if (g_State.fontTitle) DeleteObject(g_State.fontTitle);
            if (g_State.fontSub) DeleteObject(g_State.fontSub);
            if (g_State.fontBody) DeleteObject(g_State.fontBody);
            if (g_State.fontBold) DeleteObject(g_State.fontBold);
            if (g_State.fontSmall) DeleteObject(g_State.fontSmall);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

// ── Entry Point ──────────────────────────────────────────────────────────────

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)nCmdShow;

    if (pCmdLine && wcsstr(pCmdLine, L"--uninstall") != NULL) {
        return RunUninstallMode();
    }

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ZeroMemory(&g_State, sizeof(g_State));
    g_State.hInstance = hInstance;
    g_State.createDesktopShortcut = true;
    g_State.createStartMenuShortcut = true;
    g_State.launchOnFinish = true;

    wchar_t localAppData[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, localAppData))) {
        _snwprintf(g_State.installDir, MAX_PATH, L"%s\\Programs\\Voicer Studio", localAppData);
    } else if (GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH) > 0) {
        _snwprintf(g_State.installDir, MAX_PATH, L"%s\\Programs\\Voicer Studio", localAppData);
    } else {
        lstrcpynW(g_State.installDir, L"C:\\Voicer Studio", MAX_PATH);
    }

    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(icex);
    icex.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = InstallerWndProc;
    wc.hInstance = hInstance;
    wc.hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(COLOR_BG_PRIMARY);
    wc.lpszClassName = L"VoicerStudioInstallerClass";
    RegisterClassExW(&wc);

    RECT winRect = { 0, 0, WIN_WIDTH, WIN_HEIGHT };
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&winRect, style, FALSE);
    int fullW = winRect.right - winRect.left;
    int fullH = winRect.bottom - winRect.top;

    int scrW = GetSystemMetrics(SM_CXSCREEN);
    int scrH = GetSystemMetrics(SM_CYSCREEN);
    int posX = (scrW - fullW) / 2;
    int posY = (scrH - fullH) / 2;

    g_State.hwnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        L"VoicerStudioInstallerClass",
        L"Voicer Studio Setup",
        style | WS_VISIBLE,
        posX, posY, fullW, fullH,
        NULL, NULL, hInstance, NULL
    );

    if (!g_State.hwnd) {
        CoUninitialize();
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageW(g_State.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (g_State.hWorkerThread) {
        WaitForSingleObject(g_State.hWorkerThread, 2000);
        CloseHandle(g_State.hWorkerThread);
    }

    CoUninitialize();
    return 0;
}
