// Dubshaker GUI - Win32 native
// GPLv2

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <cstdio>
#include <string>
#include <thread>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

// Control IDs
#define IDC_INPUT_PATH    101
#define IDC_INPUT_BROWSE  102
#define IDC_OUTPUT_PATH   103
#define IDC_OUTPUT_BROWSE 104
#define IDC_SMOOTHNESS    105
#define IDC_SMOOTH_LABEL  106
#define IDC_ZOOM          107
#define IDC_ZOOM_LABEL    108
#define IDC_STABILIZE     109
#define IDC_PROGRESS      110
#define IDC_STATUS        111
#define IDC_PASS_COMBO    112

static HWND hInputPath, hOutputPath, hSmoothSlider, hSmoothLabel;
static HWND hZoomSlider, hZoomLabel, hStabilizeBtn, hProgress, hStatus;
static HWND hPassCombo;
static bool g_running = false;

static std::wstring BrowseFile(HWND owner, bool save) {
    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"Video Files\0*.mp4;*.avi;*.mkv;*.mov;*.wmv\0All Files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    if (save) {
        ofn.lpstrDefExt = L"mp4";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        GetSaveFileNameW(&ofn);
    } else {
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        GetOpenFileNameW(&ofn);
    }
    return path;
}

static std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(len - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, &s[0], len, nullptr, nullptr);
    return s;
}

static void SetStatus(const wchar_t* msg) {
    SetWindowTextW(hStatus, msg);
}

static void RunStabilization(HWND hwnd) {
    wchar_t inputW[MAX_PATH] = {}, outputW[MAX_PATH] = {};
    GetWindowTextW(hInputPath, inputW, MAX_PATH);
    GetWindowTextW(hOutputPath, outputW, MAX_PATH);

    if (wcslen(inputW) == 0) {
        MessageBoxW(hwnd, L"Please select an input video.", L"Dubshaker", MB_ICONWARNING);
        return;
    }
    if (wcslen(outputW) == 0) {
        // Auto-generate output path
        wcscpy_s(outputW, inputW);
        PathRemoveExtensionW(outputW);
        wcscat_s(outputW, L"_stabilized.mp4");
        SetWindowTextW(hOutputPath, outputW);
    }

    int smoothness = (int)SendMessageW(hSmoothSlider, TBM_GETPOS, 0, 0);
    int zoom = (int)SendMessageW(hZoomSlider, TBM_GETPOS, 0, 0);
    int passMode = (int)SendMessageW(hPassCombo, CB_GETCURSEL, 0, 0);

    std::string input = WideToUtf8(inputW);
    std::string output = WideToUtf8(outputW);

    g_running = true;
    EnableWindow(hStabilizeBtn, FALSE);
    SendMessageW(hProgress, PBM_SETMARQUEE, TRUE, 30);
    SetStatus(L"Starting stabilization...");

    std::thread([=]() {
        // Build command line
        wchar_t exePath[MAX_PATH];
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        PathRemoveFileSpecW(exePath);

        std::wstring cmd = std::wstring(exePath) + L"\\dubshaker.exe";
        cmd += L" \"" + std::wstring(inputW) + L"\"";
        cmd += L" \"" + std::wstring(outputW) + L"\"";
        cmd += L" --smoothness " + std::to_wstring(smoothness);
        cmd += L" --zoom " + std::to_wstring(zoom);

        if (passMode == 1) cmd += L" --pass1-only";

        STARTUPINFOW si = {};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi = {};

        std::wstring cmdMut = cmd;
        BOOL ok = CreateProcessW(nullptr, &cmdMut[0], nullptr, nullptr, FALSE,
                                  CREATE_NO_WINDOW, nullptr, exePath, &si, &pi);

        if (!ok) {
            SetStatus(L"Error: Could not start dubshaker.exe");
            g_running = false;
            EnableWindow(hStabilizeBtn, TRUE);
            SendMessageW(hProgress, PBM_SETMARQUEE, FALSE, 0);
            return;
        }

        SetStatus(L"Stabilizing... (this may take a while for large videos)");
        WaitForSingleObject(pi.hProcess, INFINITE);

        DWORD exitCode = 1;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);

        SendMessageW(hProgress, PBM_SETMARQUEE, FALSE, 0);
        g_running = false;
        EnableWindow(hStabilizeBtn, TRUE);

        if (exitCode == 0) {
            SetStatus(L"Done! Output saved successfully.");
            MessageBoxW(nullptr, L"Stabilization complete!", L"Dubshaker", MB_ICONINFORMATION);
        } else {
            SetStatus(L"Stabilization failed. Check input file.");
            MessageBoxW(nullptr, L"Stabilization failed. Make sure the input is a valid video file.",
                        L"Dubshaker", MB_ICONERROR);
        }
    }).detach();
}

static HWND CreateLabel(HWND parent, const wchar_t* text, int x, int y, int w, int h, HFONT font) {
    HWND hw = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT,
                             x, y, w, h, parent, nullptr, nullptr, nullptr);
    SendMessageW(hw, WM_SETFONT, (WPARAM)font, TRUE);
    return hw;
}

static HWND CreateEdit(HWND parent, int x, int y, int w, int h, int id, HFONT font) {
    HWND hw = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                               x, y, w, h, parent, (HMENU)(INT_PTR)id, nullptr, nullptr);
    SendMessageW(hw, WM_SETFONT, (WPARAM)font, TRUE);
    return hw;
}

static HWND CreateBtn(HWND parent, const wchar_t* text, int x, int y, int w, int h, int id, HFONT font) {
    HWND hw = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                             x, y, w, h, parent, (HMENU)(INT_PTR)id, nullptr, nullptr);
    SendMessageW(hw, WM_SETFONT, (WPARAM)font, TRUE);
    return hw;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_INPUT_BROWSE: {
            auto path = BrowseFile(hwnd, false);
            if (!path.empty()) {
                SetWindowTextW(hInputPath, path.c_str());
                // Auto-set output
                wchar_t out[MAX_PATH];
                wcscpy_s(out, path.c_str());
                PathRemoveExtensionW(out);
                wcscat_s(out, L"_stabilized.mp4");
                SetWindowTextW(hOutputPath, out);
            }
            break;
        }
        case IDC_OUTPUT_BROWSE: {
            auto path = BrowseFile(hwnd, true);
            if (!path.empty())
                SetWindowTextW(hOutputPath, path.c_str());
            break;
        }
        case IDC_STABILIZE:
            if (!g_running) RunStabilization(hwnd);
            break;
        }
        break;

    case WM_HSCROLL: {
        if ((HWND)lParam == hSmoothSlider) {
            int val = (int)SendMessageW(hSmoothSlider, TBM_GETPOS, 0, 0);
            wchar_t buf[32];
            swprintf_s(buf, L"Smoothness: %d", val);
            SetWindowTextW(hSmoothLabel, buf);
        }
        if ((HWND)lParam == hZoomSlider) {
            int val = (int)SendMessageW(hZoomSlider, TBM_GETPOS, 0, 0);
            wchar_t buf[32];
            swprintf_s(buf, L"Zoom: %d%%", val);
            SetWindowTextW(hZoomLabel, buf);
        }
        break;
    }

    case WM_CLOSE:
        if (g_running) {
            if (MessageBoxW(hwnd, L"Stabilization is running. Quit anyway?",
                           L"Dubshaker", MB_YESNO | MB_ICONQUESTION) != IDYES)
                return 0;
        }
        DestroyWindow(hwnd);
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int nCmdShow) {
    InitCommonControls();

    HFONT hFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HFONT hFontBold = CreateFontW(-16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"DubshakerGUI";
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    int winW = 580, winH = 420;
    HWND hwnd = CreateWindowExW(0, L"DubshakerGUI", L"Dubshaker - Video Stabilizer",
                                 WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                 CW_USEDEFAULT, CW_USEDEFAULT, winW, winH,
                                 nullptr, nullptr, hInstance, nullptr);

    int margin = 20, row = 15, colW = winW - 2 * margin - 80;

    // Title
    CreateLabel(hwnd, L"Dubshaker", margin, row, 200, 24, hFontBold);
    row += 35;

    // Input
    CreateLabel(hwnd, L"Input Video:", margin, row, 100, 20, hFont);
    row += 22;
    hInputPath = CreateEdit(hwnd, margin, row, colW, 24, IDC_INPUT_PATH, hFont);
    CreateBtn(hwnd, L"...", margin + colW + 5, row, 35, 24, IDC_INPUT_BROWSE, hFont);
    row += 35;

    // Output
    CreateLabel(hwnd, L"Output Video:", margin, row, 100, 20, hFont);
    row += 22;
    hOutputPath = CreateEdit(hwnd, margin, row, colW, 24, IDC_OUTPUT_PATH, hFont);
    CreateBtn(hwnd, L"...", margin + colW + 5, row, 35, 24, IDC_OUTPUT_BROWSE, hFont);
    row += 40;

    // Pass mode
    CreateLabel(hwnd, L"Mode:", margin, row, 50, 20, hFont);
    hPassCombo = CreateWindowW(L"COMBOBOX", L"",
                                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                margin + 55, row - 2, 200, 120, hwnd,
                                (HMENU)(INT_PTR)IDC_PASS_COMBO, nullptr, nullptr);
    SendMessageW(hPassCombo, WM_SETFONT, (WPARAM)hFont, TRUE);
    SendMessageW(hPassCombo, CB_ADDSTRING, 0, (LPARAM)L"Full (Analyze + Stabilize)");
    SendMessageW(hPassCombo, CB_ADDSTRING, 0, (LPARAM)L"Pass 1 Only (Analyze)");
    SendMessageW(hPassCombo, CB_SETCURSEL, 0, 0);
    row += 35;

    // Smoothness slider
    hSmoothLabel = CreateLabel(hwnd, L"Smoothness: 50", margin, row, 200, 20, hFont);
    row += 22;
    hSmoothSlider = CreateWindowW(TRACKBAR_CLASSW, L"",
                                   WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
                                   margin, row, colW + 40, 30, hwnd,
                                   (HMENU)(INT_PTR)IDC_SMOOTHNESS, nullptr, nullptr);
    SendMessageW(hSmoothSlider, TBM_SETRANGE, TRUE, MAKELONG(1, 100));
    SendMessageW(hSmoothSlider, TBM_SETPOS, TRUE, 50);
    SendMessageW(hSmoothSlider, TBM_SETTICFREQ, 10, 0);
    row += 38;

    // Zoom slider
    hZoomLabel = CreateLabel(hwnd, L"Zoom: 5%", margin, row, 200, 20, hFont);
    row += 22;
    hZoomSlider = CreateWindowW(TRACKBAR_CLASSW, L"",
                                 WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
                                 margin, row, colW + 40, 30, hwnd,
                                 (HMENU)(INT_PTR)IDC_ZOOM, nullptr, nullptr);
    SendMessageW(hZoomSlider, TBM_SETRANGE, TRUE, MAKELONG(0, 20));
    SendMessageW(hZoomSlider, TBM_SETPOS, TRUE, 5);
    SendMessageW(hZoomSlider, TBM_SETTICFREQ, 2, 0);
    row += 40;

    // Stabilize button
    hStabilizeBtn = CreateBtn(hwnd, L"Stabilize", margin, row, 120, 35, IDC_STABILIZE, hFontBold);
    row += 45;

    // Progress bar
    hProgress = CreateWindowW(PROGRESS_CLASSW, L"",
                               WS_CHILD | WS_VISIBLE | PBS_MARQUEE,
                               margin, row, colW + 40, 18, hwnd,
                               (HMENU)(INT_PTR)IDC_PROGRESS, nullptr, nullptr);
    row += 25;

    // Status
    hStatus = CreateLabel(hwnd, L"Ready.", margin, row, colW + 40, 20, hFont);

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    DeleteObject(hFont);
    DeleteObject(hFontBold);
    return (int)msg.wParam;
}
