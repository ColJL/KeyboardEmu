#define UNICODE
#define _UNICODE

#include <windows.h>

#include <string>
#include <thread>

#include "resource.h"

namespace {

constexpr wchar_t kWindowClassName[] = L"KeyboardEmuWindowClass";
constexpr int kButtonId = 1001;
constexpr int kStatusId = 1002;
constexpr int kKeyDelayInputId = 1003;
constexpr int kCharacterDelayInputId = 1004;
constexpr int kCountdownInputId = 1005;
constexpr int kAlwaysOnTopCheckboxId = 1006;
constexpr UINT kStatusUpdateMessage = WM_APP + 1;
constexpr UINT kTypingFinishedMessage = WM_APP + 2;
constexpr DWORD kDefaultKeyEventDelayMs = 8;
constexpr DWORD kDefaultCharacterDelayMs = 12;
constexpr DWORD kDefaultCountdownSeconds = 3;
constexpr UINT kMaximumDelayMs = 1000;
constexpr UINT kMaximumCountdownSeconds = 300;

HWND g_button = nullptr;
HWND g_status = nullptr;
HWND g_always_on_top_checkbox = nullptr;
HFONT g_label_font = nullptr;
bool g_always_on_top_enabled = false;

struct TypingTiming {
    DWORD key_event_delay_ms;
    DWORD character_delay_ms;
};

std::wstring CountdownStatus(DWORD seconds) {
    return L"Waiting " + std::to_wstring(seconds) + L" seconds. Focus the target window.";
}

std::wstring GetSettingsFilePath() {
    wchar_t executable_path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, executable_path, static_cast<DWORD>(std::size(executable_path)));

    std::wstring path(executable_path);
    const size_t directory_end = path.find_last_of(L"\\/");
    return (directory_end == std::wstring::npos) ? L"AutoType.ini" : path.substr(0, directory_end + 1) + L"AutoType.ini";
}

HMENU ControlId(int id) {
    return reinterpret_cast<HMENU>(static_cast<INT_PTR>(id));
}

void CreateLabelFont(HWND window) {
    HDC dc = GetDC(window);
    const int dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(window, dc);

    LOGFONTW font = {};
    GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(font), &font);
    font.lfHeight = -MulDiv(7, dpi, 72);
    g_label_font = CreateFontIndirectW(&font);
}

void ApplyLabelFont(HWND label) {
    SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(g_label_font), TRUE);
}

void SendKeyEvent(WORD vk, DWORD flags, DWORD delay_ms) {
    INPUT input = {};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = vk;
    input.ki.dwFlags = flags;
    SendInput(1, &input, sizeof(INPUT));
    Sleep(delay_ms);
}

void SendUnicodeKeyEvent(wchar_t ch, DWORD flags, DWORD delay_ms) {
    INPUT input = {};
    input.type = INPUT_KEYBOARD;
    input.ki.wScan = ch;
    input.ki.dwFlags = KEYEVENTF_UNICODE | flags;
    SendInput(1, &input, sizeof(INPUT));
    Sleep(delay_ms);
}

void SendUnicodeChar(wchar_t ch, const TypingTiming& timing) {
    SendUnicodeKeyEvent(ch, 0, timing.key_event_delay_ms);
    SendUnicodeKeyEvent(ch, KEYEVENTF_KEYUP, timing.key_event_delay_ms);
}

bool SendVirtualKeyChar(wchar_t ch, const TypingTiming& timing) {
    HKL layout = GetKeyboardLayout(0);
    SHORT mapping = VkKeyScanExW(ch, layout);
    if (mapping == -1) {
        return false;
    }

    const BYTE vk = LOBYTE(mapping);
    const BYTE shift_state = HIBYTE(mapping);

    if (shift_state & 1) {
        SendKeyEvent(VK_SHIFT, 0, timing.key_event_delay_ms);
    }
    if (shift_state & 2) {
        SendKeyEvent(VK_CONTROL, 0, timing.key_event_delay_ms);
    }
    if (shift_state & 4) {
        SendKeyEvent(VK_MENU, 0, timing.key_event_delay_ms);
    }

    SendKeyEvent(vk, 0, timing.key_event_delay_ms);
    SendKeyEvent(vk, KEYEVENTF_KEYUP, timing.key_event_delay_ms);

    if (shift_state & 4) {
        SendKeyEvent(VK_MENU, KEYEVENTF_KEYUP, timing.key_event_delay_ms);
    }
    if (shift_state & 2) {
        SendKeyEvent(VK_CONTROL, KEYEVENTF_KEYUP, timing.key_event_delay_ms);
    }
    if (shift_state & 1) {
        SendKeyEvent(VK_SHIFT, KEYEVENTF_KEYUP, timing.key_event_delay_ms);
    }

    return true;
}

void SetStatusText(HWND window, const std::wstring& text) {
    SetWindowTextW(window, text.c_str());
}

std::wstring GetClipboardText(HWND owner) {
    if (!OpenClipboard(owner)) {
        return L"";
    }

    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (!data) {
        CloseClipboard();
        return L"";
    }

    const auto* raw = static_cast<const wchar_t*>(GlobalLock(data));
    if (!raw) {
        CloseClipboard();
        return L"";
    }

    std::wstring text(raw);
    GlobalUnlock(data);
    CloseClipboard();
    return text;
}

void SendText(const std::wstring& text, const TypingTiming& timing) {
    for (size_t index = 0; index < text.size(); ++index) {
        const wchar_t ch = text[index];
        if (ch == L'\r' || ch == L'\n') {
            // Text controls interpret an Enter keypress as their native line ending.
            if (ch == L'\r' && index + 1 < text.size() && text[index + 1] == L'\n') {
                ++index;
            }
            SendKeyEvent(VK_RETURN, 0, timing.key_event_delay_ms);
            SendKeyEvent(VK_RETURN, KEYEVENTF_KEYUP, timing.key_event_delay_ms);
            Sleep(timing.character_delay_ms);
            continue;
        }

        if (!SendVirtualKeyChar(ch, timing)) {
            SendUnicodeChar(ch, timing);
        }
        Sleep(timing.character_delay_ms);
    }
}

DWORD GetDelay(HWND window, int control_id, DWORD default_value) {
    BOOL converted = FALSE;
    UINT value = GetDlgItemInt(window, control_id, &converted, FALSE);
    if (!converted) {
        return default_value;
    }
    return min(value, kMaximumDelayMs);
}

DWORD GetCountdownSeconds(HWND window) {
    BOOL converted = FALSE;
    UINT value = GetDlgItemInt(window, kCountdownInputId, &converted, FALSE);
    if (!converted) {
        return kDefaultCountdownSeconds;
    }
    return min(value, kMaximumCountdownSeconds);
}

DWORD LoadSetting(const wchar_t* key, DWORD default_value, DWORD maximum_value) {
    const std::wstring settings_path = GetSettingsFilePath();
    return min(GetPrivateProfileIntW(L"Settings", key, default_value, settings_path.c_str()), maximum_value);
}

void SaveSettings(HWND window) {
    const std::wstring settings_path = GetSettingsFilePath();
    const std::wstring countdown = std::to_wstring(GetCountdownSeconds(window));
    const std::wstring key_delay = std::to_wstring(GetDelay(window, kKeyDelayInputId, kDefaultKeyEventDelayMs));
    const std::wstring character_delay = std::to_wstring(GetDelay(window, kCharacterDelayInputId, kDefaultCharacterDelayMs));
    const std::wstring always_on_top = std::to_wstring(g_always_on_top_enabled);

    WritePrivateProfileStringW(L"Settings", L"CountdownSeconds", countdown.c_str(), settings_path.c_str());
    WritePrivateProfileStringW(L"Settings", L"KeyDelayMs", key_delay.c_str(), settings_path.c_str());
    WritePrivateProfileStringW(L"Settings", L"CharacterDelayMs", character_delay.c_str(), settings_path.c_str());
    WritePrivateProfileStringW(L"Settings", L"AlwaysOnTop", always_on_top.c_str(), settings_path.c_str());
}

void ApplyAlwaysOnTop(HWND window, bool enabled) {
    SetWindowPos(
        window,
        enabled ? HWND_TOPMOST : HWND_NOTOPMOST,
        0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE
    );
}

void StartTypingSequence(HWND window) {
    EnableWindow(g_button, FALSE);
    const TypingTiming timing = {
        GetDelay(window, kKeyDelayInputId, kDefaultKeyEventDelayMs),
        GetDelay(window, kCharacterDelayInputId, kDefaultCharacterDelayMs),
    };
    const DWORD countdown_seconds = GetCountdownSeconds(window);
    SetStatusText(g_status, CountdownStatus(countdown_seconds));

    std::thread([window, timing, countdown_seconds]() {
        for (DWORD seconds = countdown_seconds; seconds > 0; --seconds) {
            Sleep(1000);
            if (seconds > 1) {
                PostMessageW(window, kStatusUpdateMessage, 0, reinterpret_cast<LPARAM>(new std::wstring(CountdownStatus(seconds - 1))));
            }
        }

        std::wstring text = GetClipboardText(window);
        if (!text.empty()) {
            SendText(text, timing);
        }

        PostMessageW(window, kTypingFinishedMessage, static_cast<WPARAM>(text.empty()), 0);
    }).detach();
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    switch (message) {
    case WM_CREATE: {
        CreateLabelFont(window);
        const std::wstring countdown = std::to_wstring(LoadSetting(L"CountdownSeconds", kDefaultCountdownSeconds, kMaximumCountdownSeconds));
        const std::wstring key_delay = std::to_wstring(LoadSetting(L"KeyDelayMs", kDefaultKeyEventDelayMs, kMaximumDelayMs));
        const std::wstring character_delay = std::to_wstring(LoadSetting(L"CharacterDelayMs", kDefaultCharacterDelayMs, kMaximumDelayMs));
        g_always_on_top_enabled = LoadSetting(L"AlwaysOnTop", 0, 1) != 0;
        g_button = CreateWindowW(
            L"BUTTON",
            L"Type Now",
            WS_TABSTOP | WS_VISIBLE | WS_CHILD | BS_OWNERDRAW,
            12, 12, 240, 28,
            window,
            ControlId(kButtonId),
            nullptr,
            nullptr
        );

        g_status = CreateWindowW(
            L"STATIC",
            L"Ready.",
            WS_VISIBLE | WS_CHILD,
            12, 142, 240, 18,
            window,
            ControlId(kStatusId),
            nullptr,
            nullptr
        );

        HWND label = CreateWindowW(
            L"STATIC",
            L"Countdown (seconds):",
            WS_VISIBLE | WS_CHILD,
            12, 52, 140, 20,
            window,
            nullptr,
            nullptr,
            nullptr
        );
        ApplyLabelFont(label);

        CreateWindowW(
            L"EDIT",
            countdown.c_str(),
            WS_VISIBLE | WS_CHILD | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | ES_NUMBER | ES_RIGHT,
            195, 50, 55, 22,
            window,
            ControlId(kCountdownInputId),
            nullptr,
            nullptr
        );

        label = CreateWindowW(
            L"STATIC",
            L"Key delay (ms):",
            WS_VISIBLE | WS_CHILD,
            12, 80, 120, 20,
            window,
            nullptr,
            nullptr,
            nullptr
        );
        ApplyLabelFont(label);

        CreateWindowW(
            L"EDIT",
            key_delay.c_str(),
            WS_VISIBLE | WS_CHILD | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | ES_NUMBER | ES_RIGHT,
            195, 78, 55, 22,
            window,
            ControlId(kKeyDelayInputId),
            nullptr,
            nullptr
        );

        label = CreateWindowW(
            L"STATIC",
            L"Character delay (ms):",
            WS_VISIBLE | WS_CHILD,
            12, 108, 120, 20,
            window,
            nullptr,
            nullptr,
            nullptr
        );
        ApplyLabelFont(label);

        CreateWindowW(
            L"EDIT",
            character_delay.c_str(),
            WS_VISIBLE | WS_CHILD | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | ES_NUMBER | ES_RIGHT,
            195, 106, 55, 22,
            window,
            ControlId(kCharacterDelayInputId),
            nullptr,
            nullptr
        );
        g_always_on_top_checkbox = CreateWindowW(
            L"BUTTON",
            L"Always on Top",
            WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX | BS_OWNERDRAW,
            12, 170, 160, 22,
            window,
            ControlId(kAlwaysOnTopCheckboxId),
            nullptr,
            nullptr
        );
        ApplyAlwaysOnTop(window, g_always_on_top_enabled);
        SetFocus(GetDlgItem(window, kCountdownInputId));
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(w_param) == kButtonId) {
            StartTypingSequence(window);
        } else if (LOWORD(w_param) == kAlwaysOnTopCheckboxId && HIWORD(w_param) == BN_CLICKED) {
            g_always_on_top_enabled = !g_always_on_top_enabled;
            InvalidateRect(g_always_on_top_checkbox, nullptr, TRUE);
            ApplyAlwaysOnTop(window, g_always_on_top_enabled);
        }
        return 0;
    case kStatusUpdateMessage: {
        auto* text = reinterpret_cast<std::wstring*>(l_param);
        if (text) {
            SetStatusText(g_status, *text);
            delete text;
        }
        return 0;
    }
    case kTypingFinishedMessage:
        if (w_param != 0) {
            SetStatusText(g_status, L"Clipboard is empty or unavailable.");
        } else {
            SetStatusText(g_status, L"Done.");
        }
        EnableWindow(g_button, TRUE);
        return 0;
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkColor(dc, RGB(0, 0, 0));
        return reinterpret_cast<LRESULT>(GetStockObject(BLACK_BRUSH));
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkColor(dc, RGB(0, 0, 0));
        return reinterpret_cast<LRESULT>(GetStockObject(BLACK_BRUSH));
    }
    case WM_DRAWITEM: {
        const auto* draw = reinterpret_cast<const DRAWITEMSTRUCT*>(l_param);
        if (!draw || (draw->CtlID != kButtonId && draw->CtlID != kAlwaysOnTopCheckboxId)) {
            return DefWindowProcW(window, message, w_param, l_param);
        }

        FillRect(draw->hDC, &draw->rcItem, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        SetBkMode(draw->hDC, TRANSPARENT);
        SetTextColor(draw->hDC, (draw->itemState & ODS_DISABLED) ? RGB(128, 128, 128) : RGB(255, 255, 255));
        if (draw->CtlID == kButtonId) {
            FrameRect(draw->hDC, &draw->rcItem, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
            DrawTextW(draw->hDC, L"Type Now", -1, const_cast<RECT*>(&draw->rcItem), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            RECT checkbox = {draw->rcItem.left, draw->rcItem.top + 3, draw->rcItem.left + 16, draw->rcItem.top + 19};
            FrameRect(draw->hDC, &checkbox, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
            if (g_always_on_top_enabled) {
                SetTextColor(draw->hDC, RGB(255, 255, 255));
                DrawTextW(draw->hDC, L"X", -1, &checkbox, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            RECT text_area = draw->rcItem;
            text_area.left += 24;
            DrawTextW(draw->hDC, L"Always on Top", -1, &text_area, DT_VCENTER | DT_SINGLELINE);
        }
        if (draw->CtlID == kButtonId && (draw->itemState & ODS_FOCUS)) {
            DrawFocusRect(draw->hDC, &draw->rcItem);
        }
        return TRUE;
    }
    case WM_DESTROY:
        SaveSettings(window);
        DeleteObject(g_label_font);
        g_label_font = nullptr;
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, w_param, l_param);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClassName;
    wc.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));

    if (!RegisterClassExW(&wc)) {
        return 0;
    }

    HWND window = CreateWindowExW(
        WS_EX_CONTROLPARENT,
        kWindowClassName,
        L"AutoType",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 275, 235,
        nullptr,
        nullptr,
        instance,
        nullptr
    );

    if (!window) {
        return 0;
    }

    SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(wc.hIcon));
    SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(wc.hIconSm));
    ShowWindow(window, show_command);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    return 0;
}
