#define UNICODE
#define _UNICODE

#include <windows.h>

#include <string>
#include <thread>

namespace {

constexpr wchar_t kWindowClassName[] = L"KeyboardEmuWindowClass";
constexpr int kButtonId = 1001;
constexpr int kStatusId = 1002;
constexpr UINT kStatusUpdateMessage = WM_APP + 1;
constexpr UINT kTypingFinishedMessage = WM_APP + 2;

HWND g_button = nullptr;
HWND g_status = nullptr;

HMENU ControlId(int id) {
    return reinterpret_cast<HMENU>(static_cast<INT_PTR>(id));
}

void SendKeyEvent(WORD vk, DWORD flags) {
    INPUT input = {};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = vk;
    input.ki.dwFlags = flags;
    SendInput(1, &input, sizeof(INPUT));
}

void SendUnicodeChar(wchar_t ch) {
    INPUT inputs[2] = {};

    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wScan = ch;
    inputs[0].ki.dwFlags = KEYEVENTF_UNICODE;

    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wScan = ch;
    inputs[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;

    SendInput(2, inputs, sizeof(INPUT));
}

bool SendVirtualKeyChar(wchar_t ch) {
    HKL layout = GetKeyboardLayout(0);
    SHORT mapping = VkKeyScanExW(ch, layout);
    if (mapping == -1) {
        return false;
    }

    const BYTE vk = LOBYTE(mapping);
    const BYTE shift_state = HIBYTE(mapping);

    if (shift_state & 1) {
        SendKeyEvent(VK_SHIFT, 0);
    }
    if (shift_state & 2) {
        SendKeyEvent(VK_CONTROL, 0);
    }
    if (shift_state & 4) {
        SendKeyEvent(VK_MENU, 0);
    }

    SendKeyEvent(vk, 0);
    SendKeyEvent(vk, KEYEVENTF_KEYUP);

    if (shift_state & 4) {
        SendKeyEvent(VK_MENU, KEYEVENTF_KEYUP);
    }
    if (shift_state & 2) {
        SendKeyEvent(VK_CONTROL, KEYEVENTF_KEYUP);
    }
    if (shift_state & 1) {
        SendKeyEvent(VK_SHIFT, KEYEVENTF_KEYUP);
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

void SendText(const std::wstring& text) {
    for (wchar_t ch : text) {
        if (!SendVirtualKeyChar(ch)) {
            SendUnicodeChar(ch);
        }
    }
}

void StartTypingSequence(HWND window) {
    EnableWindow(g_button, FALSE);
    SetStatusText(g_status, L"Waiting 3 seconds. Focus the target window.");

    std::thread([window]() {
        Sleep(1000);
        PostMessageW(window, kStatusUpdateMessage, 0, reinterpret_cast<LPARAM>(new std::wstring(L"Waiting 2 seconds. Focus the target window.")));

        Sleep(1000);
        PostMessageW(window, kStatusUpdateMessage, 0, reinterpret_cast<LPARAM>(new std::wstring(L"Waiting 1 second. Focus the target window.")));

        Sleep(1000);
        std::wstring text = GetClipboardText(window);
        if (!text.empty()) {
            SendText(text);
        }

        PostMessageW(window, kTypingFinishedMessage, static_cast<WPARAM>(text.empty()), 0);
    }).detach();
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    switch (message) {
    case WM_CREATE: {
        g_button = CreateWindowW(
            L"BUTTON",
            L"Type Clipboard After 3 Seconds",
            WS_TABSTOP | WS_VISIBLE | WS_CHILD | BS_DEFPUSHBUTTON,
            20, 20, 260, 36,
            window,
            ControlId(kButtonId),
            nullptr,
            nullptr
        );

        g_status = CreateWindowW(
            L"STATIC",
            L"Ready.",
            WS_VISIBLE | WS_CHILD,
            20, 72, 320, 24,
            window,
            ControlId(kStatusId),
            nullptr,
            nullptr
        );
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(w_param) == kButtonId) {
            StartTypingSequence(window);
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
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, w_param, l_param);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);

    if (!RegisterClassW(&wc)) {
        return 0;
    }

    HWND window = CreateWindowExW(
        0,
        kWindowClassName,
        L"KeyboardEmu",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 370, 155,
        nullptr,
        nullptr,
        instance,
        nullptr
    );

    if (!window) {
        return 0;
    }

    ShowWindow(window, show_command);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return 0;
}
