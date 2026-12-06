#include "vj_host_common.hpp"

#ifdef _WIN32
namespace vj {

inline void enable_host_dpi_awareness() noexcept {
#ifdef _WIN32
    static bool s_attempted = false;
    if (s_attempted) return;
    s_attempted = true;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        using FnSetDpiCtx = BOOL(WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<FnSetDpiCtx>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (fn) {
            if (fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4))) ||
                fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-3)))) {
                return;
            }
        }
    }
    SetProcessDPIAware();
#endif
}

#ifdef _WIN32
inline HWND create_vj_win32_window(
    const RuntimeConfig& cfg,
    bool hidden_window,
    const wchar_t* class_name,
    WNDPROC wnd_proc,
    void* user_data,
    uint32_t& out_client_w,
    uint32_t& out_client_h
) {
    enable_host_dpi_awareness();
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = class_name;
    RegisterClassExW(&wc);

    const DWORD style    = (cfg.window_mode == WindowMode::Windowed) ? WS_OVERLAPPEDWINDOW : WS_POPUP;
    const DWORD vis_flag = hidden_window ? 0u : WS_VISIBLE;

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    const int mon_w  = (std::max)(640, static_cast<int>(mi.rcMonitor.right - mi.rcMonitor.left));
    const int mon_h  = (std::max)(480, static_cast<int>(mi.rcMonitor.bottom - mi.rcMonitor.top));
    const int work_w = (std::max)(640, static_cast<int>(mi.rcWork.right - mi.rcWork.left));
    const int work_h = (std::max)(480, static_cast<int>(mi.rcWork.bottom - mi.rcWork.top));

    int pos_x = mi.rcMonitor.left;
    int pos_y = mi.rcMonitor.top;
    int win_w = mon_w;
    int win_h = mon_h;
    if (cfg.window_mode == WindowMode::Windowed || hidden_window) {
        int client_w = static_cast<int>(cfg.render_width);
        int client_h = static_cast<int>(cfg.render_height);
        if (!hidden_window && (client_w > work_w - 32 || client_h > work_h - 64)) {
            const double sx = static_cast<double>(work_w - 32) / static_cast<double>(client_w);
            const double sy = static_cast<double>(work_h - 64) / static_cast<double>(client_h);
            const double sc = (std::min)(sx, sy);
            client_w = (std::max)(640, static_cast<int>(client_w * sc));
            client_h = (std::max)(480, static_cast<int>(client_h * sc));
        }
        RECT wr{0, 0, client_w, client_h};
        AdjustWindowRectEx(&wr, style, FALSE, 0);
        win_w = wr.right - wr.left;
        win_h = wr.bottom - wr.top;
        pos_x = mi.rcWork.left + (work_w - win_w) / 2;
        pos_y = mi.rcWork.top  + (work_h - win_h) / 2;
    }

    HWND hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"Viewtiful Joe Revival (GVFJ08) - Windows Native Port",
        style | vis_flag,
        pos_x, pos_y, win_w, win_h,
        nullptr, nullptr, wc.hInstance, nullptr
    );
    if (!hwnd) {
        return nullptr;
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(user_data));
    if (!hidden_window) {
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
    }

    out_client_w = cfg.render_width;
    out_client_h = cfg.render_height;
    if (!hidden_window && cfg.window_mode != WindowMode::ExclusiveFullscreen) {
        RECT cr{};
        if (GetClientRect(hwnd, &cr) && cr.right > cr.left && cr.bottom > cr.top) {
            out_client_w = static_cast<uint32_t>(cr.right - cr.left);
            out_client_h = static_cast<uint32_t>(cr.bottom - cr.top);
        }
    }
    return hwnd;
}

inline bool pump_win32_window_messages(HWND hwnd, bool& close_requested, std::string* out_stop_reason = nullptr) {
    if (close_requested) {
        if (out_stop_reason) *out_stop_reason = "close_requested";
        return false;
    }
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            if (out_stop_reason) *out_stop_reason = "WM_QUIT";
            close_requested = true;
            return false;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (close_requested) {
            if (out_stop_reason) *out_stop_reason = "window_close";
            return false;
        }
    }
    if (hwnd && !IsWindow(hwnd)) {
        if (out_stop_reason) *out_stop_reason = "invalid_hwnd";
        close_requested = true;
        return false;
    }
    return true;
}
#endif

} // namespace vj
#endif
