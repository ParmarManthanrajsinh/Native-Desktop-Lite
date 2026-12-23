// ==WindhawkMod==
// @id              native-desktop-lite
// @name            Native Desktop Lite
// @description     Tiling window manager with GlazeWM-style shortcuts and a transparent Zebar-style bar.
// @version         0.5.0
// @author          Manthan
// @include         windhawk.exe
// @compilerOptions -lshell32 -lgdi32 -luser32 -ldwmapi -lgdiplus -lwininet -lshlwapi
// @license         MIT
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Native Desktop Lite

A native C++ desktop utility inspired by GlazeWM and Zebar.

![Status bar](https://raw.githubusercontent.com/YOUR-USERNAME/YOUR-REPO/main/bar-preview.png)

## Bar
Transparent background with rounded widgets: workspaces (click or scroll),
focused window title, date and time, network, battery, CPU, RAM, layout
direction (click to toggle) and a badge for resize or paused mode.

## Shortcuts (GlazeWM defaults)
| Keys | Action |
|---|---|
| Alt+H/J/K/L or arrows | Focus left/down/up/right |
| Alt+Shift+H/J/K/L or arrows | Move window |
| Alt+U / Alt+P | Narrower / wider |
| Alt+I / Alt+O | Shorter / taller |
| Alt+R | Resize mode (H/J/K/L or arrows; Esc or Enter to leave) |
| Alt+V | Toggle layout direction |
| Alt+Space | Cycle focus: tiled, floating, fullscreen |
| Alt+Shift+Space | Toggle floating |
| Alt+T | Toggle tiling |
| Alt+F | Toggle fullscreen |
| Alt+M | Minimize |
| Alt+Shift+Q | Close window |
| Alt+Enter | Open terminal |
| Win+Q | Close window (replaces Windows Search) |
| Win+B | Open browser (replaces system tray focus) |
| Alt+1..9 | Switch workspace |
| Alt+Shift+1..9 | Move window to workspace and follow it |
| Alt+A / Alt+S | Previous / next occupied workspace |
| Alt+D | Last used workspace |
| Alt+Shift+P | Pause (releases all other shortcuts) |
| Alt+Shift+R | Reload settings |
| Alt+Shift+W | Redraw windows |
| Alt+Shift+E | Exit (toggle the mod to start again) |

## Limitations
- Primary monitor only.
- Elevated (administrator) windows are left alone.
- Focus borders need Windows 11.
- Workspaces hide and show windows; they are not Windows virtual desktops.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- enableTiling: true
  $name: Enable tiling
- enableBar: true
  $name: Enable status bar
- masterRatio: 60
  $name: Master size (%)
- windowGap: 8
  $name: Window gap (pixels at 100% scaling)
- barHeight: 38
  $name: Bar height (pixels at 100% scaling)
- barOpacity: 0
  $name: Bar background opacity (%)
  $description: 0 is fully transparent. Widgets stay readable.
- accentColor: "#7AA2F7"
  $name: Accent color (#RRGGBB)
- focusBorder: true
  $name: Highlight focused window (Windows 11)
- terminal: wt.exe
  $name: Terminal for Alt+Enter
- winShortcuts: true
  $name: Win+Q closes, Win+B opens the browser
- browser: ""
  $name: Browser for Win+B
  $description: Full path or exe name. Leave empty for your default browser.
- rules:
  - - match: Calculator
      $name: Match text
    - by: title
      $name: Match by
      $options:
      - process: Process name (exact)
      - class: Window class (exact)
      - title: Title contains
    - action: float
      $name: Action
      $options:
      - float: Float
      - ignore: Ignore
      - workspace1: Send to workspace 1
      - workspace2: Send to workspace 2
      - workspace3: Send to workspace 3
      - workspace4: Send to workspace 4
      - workspace5: Send to workspace 5
      - workspace6: Send to workspace 6
      - workspace7: Send to workspace 7
      - workspace8: Send to workspace 8
      - workspace9: Send to workspace 9
  $name: Window rules
*/
// ==/WindhawkModSettings==

#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <wininet.h>
#include <shlwapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <map>
#include <string>
#include <vector>
using std::max;
using std::min;
#include <gdiplus.h>

namespace
{
    constexpr int k_workspace_count = 9;
    constexpr UINT_PTR k_clock_timer_id = 1;
    constexpr UINT_PTR k_layout_timer_id = 2;
    constexpr UINT k_layout_delay_ms = 60;
    constexpr UINT k_message_settings = WM_APP + 11;
    constexpr UINT k_message_appbar = WM_APP + 12;
    constexpr UINT k_message_win_key = WM_APP + 13;
    constexpr WORD k_unassigned_key = 0xE8;
    constexpr int k_resize_id_base = 200;
    constexpr int k_hit_direction = 100;
    constexpr int k_hit_mode = 101;
    constexpr wchar_t k_window_class[] = L"NativeDesktopLiteWindow";
    constexpr wchar_t k_window_title[] = L"Native Desktop Lite";
    // Set on every window we hide, so a later run can recover it after a crash.
    constexpr wchar_t k_hidden_prop[] = L"NativeDesktopLiteHidden";
    constexpr DWORD k_dwm_border_color = 34;           // DWMWA_BORDER_COLOR
    constexpr COLORREF k_dwm_default_color = 0xFFFFFFFF;

    struct Settings
    {
        bool enable_tiling = true;
        bool enable_bar = true;
        bool focus_border = true;
        int master_ratio = 60;
        int window_gap = 8;
        int bar_height = 38;
        int bar_opacity = 0;
        COLORREF accent = RGB(0x7A, 0xA2, 0xF7);
        std::wstring terminal = L"wt.exe";
        std::wstring browser;
    } g_settings;

    enum class MatchBy { Process, Class, Title };

    struct Rule
    {
        std::wstring match;
        MatchBy by = MatchBy::Process;
        bool ignore = false;
        bool floating = false;
        int workspace = -1;
    };

    struct ManagedWindow
    {
        bool floating = false;
        bool fullscreen = false;
        bool has_placement = false;
        int weight = 100;  // share of the stack
        WINDOWPLACEMENT placement{};
    };

    struct Workspace
    {
        std::vector<HWND> windows;
        int ratio = 0;  // 0 = use the setting
        bool vertical = false;
        HWND last_focus = nullptr;
    };

    enum class Command
    {
        Focus, Move, Width, Height, ResizeMode, Direction, CycleFocus, Floating, Tiling,
        Fullscreen, Minimize, Close, Exit, Reload, Redraw, Pause, Terminal,
        Workspace, MoveToWorkspace, PreviousWorkspace, NextWorkspace, RecentWorkspace
    };

    enum Direction { Left, Down, Up, Right };

    struct Binding
    {
        UINT modifiers;
        UINT key;
        Command command;
        int argument;
    };

    // Everything the bar shows. It is redrawn only when this changes.
    struct BarState
    {
        int width = 0, height = 0, text_size = 0, opacity = 0;
        COLORREF accent = 0;
        int active = 0;
        unsigned occupied = 0;  // one bit per workspace
        bool vertical = false, paused = false, resizing = false;
        std::wstring title, date, clock;
        bool online = false, charging = false;
        int battery = -1;  // -1 = no battery
        int cpu = 0, ram = 0;
        bool operator==(const BarState&) const = default;
    };

    BarState g_drawn_state;
    HWINEVENTHOOK g_title_hook = nullptr;
    DWORD g_title_process = 0;
    std::array<Workspace, k_workspace_count> g_workspaces;
    std::map<HWND, ManagedWindow> g_windows;
    std::vector<HWND> g_hidden_by_mod;
    std::vector<Rule> g_rules;
    std::vector<Binding> g_bindings;
    std::vector<Binding> g_resize_bindings;
    std::vector<std::pair<RECT, int>> g_hit_areas;
    int g_active_workspace = 0;
    int g_recent_workspace = 0;
    bool g_resize_mode = false;
    std::atomic<bool> g_paused{ false };
    std::atomic<bool> g_win_shortcuts{ true };  // also read by the keyboard thread
    bool g_exit_requested = false;
    HWND g_bar_window = nullptr;
    HWND g_bordered_window = nullptr;
    HANDLE g_main_thread = nullptr;
    HANDLE g_tool_mutex = nullptr;
    DWORD g_main_thread_id = 0;
    bool g_appbar_registered = false;
    UINT g_taskbar_created_message = 0;
    FILETIME g_previous_idle{};
    FILETIME g_previous_kernel{};
    FILETIME g_previous_user{};
    int g_cpu_usage = 0;

    void RenderBar();
    void CALLBACK WinEventCallback(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);

    bool Contains(const std::vector<HWND>& items, HWND value)
    {
        return std::find(items.begin(), items.end(), value) != items.end();
    }

    void Erase(std::vector<HWND>& items, HWND value)
    {
        items.erase(std::remove(items.begin(), items.end(), value), items.end());
    }

    int Scale(int value)
    {
        const UINT dpi = g_bar_window ? GetDpiForWindow(g_bar_window) : 96;
        return MulDiv(value, dpi ? dpi : 96, 96);
    }

    Workspace& ActiveWorkspace()
    {
        return g_workspaces[g_active_workspace];
    }

    int FindWorkspace(HWND window)
    {
        for (int i = 0; i < k_workspace_count; ++i)
        {
            if (Contains(g_workspaces[i].windows, window))
                return i;
        }
        return -1;
    }

    bool IsCloaked(HWND window)
    {
        DWORD cloaked = 0;
        return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0;
    }

    bool IsOnPrimaryMonitor(HWND window)
    {
        return MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) ==
               MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    }

    bool IsShown(HWND window)
    {
        return IsWindow(window) && IsWindowVisible(window) && !IsIconic(window) &&
               !IsCloaked(window) && IsOnPrimaryMonitor(window);
    }

    bool IsManagedWindowCandidate(HWND window)
    {
        if (!IsShown(window))
            return false;

        if (GetAncestor(window, GA_ROOT) != window || GetWindow(window, GW_OWNER) != nullptr)
            return false;

        const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
        const LONG_PTR ex_style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if ((style & WS_CHILD) != 0 || (ex_style & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) != 0)
            return false;

        // Skips splash screens, tooltips, menus and other popups.
        if ((style & WS_CAPTION) != WS_CAPTION && (style & WS_THICKFRAME) == 0)
            return false;

        wchar_t class_name[128]{};
        GetClassNameW(window, class_name, ARRAYSIZE(class_name));
        for (const wchar_t* excluded : { L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"Progman",
                                         L"WorkerW", L"Windows.UI.Core.CoreWindow", k_window_class })
        {
            if (wcscmp(class_name, excluded) == 0)
                return false;
        }

        DWORD process_id = 0;
        GetWindowThreadProcessId(window, &process_id);
        if (process_id == GetCurrentProcessId() || IsHungAppWindow(window))
            return false;

        // Fails for windows we aren't allowed to move (elevated apps).
        return SetWindowPos(window, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
    }

    std::wstring GetProcessName(HWND window)
    {
        DWORD process_id = 0;
        GetWindowThreadProcessId(window, &process_id);
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
        if (!process)
            return L"";

        wchar_t path[MAX_PATH]{};
        DWORD size = ARRAYSIZE(path);
        const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &size);
        CloseHandle(process);
        if (!ok)
            return L"";

        const wchar_t* slash = wcsrchr(path, L'\\');
        return slash ? slash + 1 : path;
    }

    const Rule* MatchRule(HWND window)
    {
        wchar_t class_name[256]{};
        wchar_t title[512]{};
        GetClassNameW(window, class_name, ARRAYSIZE(class_name));
        GetWindowTextW(window, title, ARRAYSIZE(title));
        const std::wstring process_name = GetProcessName(window);

        for (const Rule& rule : g_rules)
        {
            bool matched = false;
            if (rule.by == MatchBy::Process)
                matched = _wcsicmp(process_name.c_str(), rule.match.c_str()) == 0;
            else if (rule.by == MatchBy::Class)
                matched = _wcsicmp(class_name, rule.match.c_str()) == 0;
            else
                matched = FindStringOrdinal(FIND_FROMSTART, title, -1, rule.match.c_str(), -1, TRUE) >= 0;

            if (matched)
                return &rule;
        }
        return nullptr;
    }

    void SetBorder(HWND window, COLORREF color)
    {
        DwmSetWindowAttribute(window, k_dwm_border_color, &color, sizeof(color));
    }

    void UpdateBorder()
    {
        HWND focused = GetForegroundWindow();
        if (!g_settings.focus_border || g_paused || !g_windows.count(focused))
            focused = nullptr;

        if (g_bordered_window && g_bordered_window != focused)
            SetBorder(g_bordered_window, k_dwm_default_color);
        g_bordered_window = focused;
        if (focused)
            SetBorder(focused, g_settings.accent);
    }

    void HideWindowByMod(HWND window)
    {
        if (!IsWindow(window) || !IsWindowVisible(window))
            return;
        if (!Contains(g_hidden_by_mod, window))
            g_hidden_by_mod.push_back(window);
        SetPropW(window, k_hidden_prop, reinterpret_cast<HANDLE>(1));
        ShowWindow(window, SW_HIDE);
    }

    void ShowWindowByMod(HWND window)
    {
        if (!IsWindow(window) || !Contains(g_hidden_by_mod, window))
            return;
        // SW_SHOWNA keeps a minimized window minimized instead of leaving it hidden.
        ShowWindow(window, SW_SHOWNA);
        RemovePropW(window, k_hidden_prop);
        Erase(g_hidden_by_mod, window);
    }

    BOOL CALLBACK RecoverHiddenWindow(HWND window, LPARAM)
    {
        if (GetPropW(window, k_hidden_prop))
        {
            ShowWindow(window, SW_SHOWNA);
            RemovePropW(window, k_hidden_prop);
        }
        return TRUE;
    }

    void RestoreOriginalWindows()
    {
        const std::vector<HWND> hidden = g_hidden_by_mod;
        for (HWND window : hidden)
            ShowWindowByMod(window);

        for (auto& [window, managed] : g_windows)
        {
            if (!IsWindow(window))
                continue;
            SetBorder(window, k_dwm_default_color);
            if (!managed.has_placement)
                continue;
            WINDOWPLACEMENT placement = managed.placement;
            if (IsIconic(window))
                placement.showCmd = SW_SHOWMINNOACTIVE;
            SetWindowPlacement(window, &placement);
        }
    }

    void RemoveWindow(HWND window)
    {
        for (auto& workspace : g_workspaces)
        {
            Erase(workspace.windows, window);
            if (workspace.last_focus == window)
                workspace.last_focus = nullptr;
        }
        g_windows.erase(window);
        Erase(g_hidden_by_mod, window);
        if (g_bordered_window == window)
            g_bordered_window = nullptr;
    }

    bool AddWindow(HWND window)
    {
        if (FindWorkspace(window) >= 0 || !IsManagedWindowCandidate(window))
            return false;

        const Rule* rule = MatchRule(window);
        if (rule && rule->ignore)
            return false;

        ManagedWindow managed;
        managed.placement.length = sizeof(managed.placement);
        managed.has_placement = GetWindowPlacement(window, &managed.placement) != FALSE;
        // Fixed-size windows can't be tiled, so they float.
        const bool resizable = (GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME) != 0;
        managed.floating = !resizable || (rule && rule->floating);
        g_windows[window] = managed;

        const int target = (rule && rule->workspace >= 0) ? rule->workspace : g_active_workspace;
        g_workspaces[target].windows.push_back(window);
        if (target != g_active_workspace)
            HideWindowByMod(window);
        return true;
    }

    BOOL CALLBACK EnumWindowsForScan(HWND window, LPARAM)
    {
        AddWindow(window);
        return TRUE;
    }

    // Visible windows on the current workspace. group: -1 all, 0 tiled, 1 floating, 2 fullscreen.
    std::vector<HWND> VisibleWindows(int group = -1)
    {
        std::vector<HWND> result;
        for (HWND window : ActiveWorkspace().windows)
        {
            if (!IsShown(window) || IsHungAppWindow(window))
                continue;
            const ManagedWindow& managed = g_windows[window];
            const int kind = managed.fullscreen ? 2 : managed.floating ? 1 : 0;
            if (group < 0 || group == kind)
                result.push_back(window);
        }
        return result;
    }

    bool GetWorkArea(RECT& area)
    {
        // The bar is an AppBar, so the work area already excludes it.
        return SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0) != FALSE;
    }

    // Places the visible frame of the window on `rect`, ignoring the invisible resize border.
    void ApplyWindowRect(HWND window, RECT rect)
    {
        if (IsZoomed(window))
            ShowWindow(window, SW_RESTORE);

        RECT outer{}, frame{};
        const bool known = GetWindowRect(window, &outer);
        if (known &&
            SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
        {
            rect.left -= frame.left - outer.left;
            rect.top -= frame.top - outer.top;
            rect.right += outer.right - frame.right;
            rect.bottom += outer.bottom - frame.bottom;
        }

        // Moving a window to where it already is still makes the app do work.
        if (known && EqualRect(&outer, &rect))
            return;

        SetWindowPos(window, nullptr,
            rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }

    int WorkspaceRatio()
    {
        return ActiveWorkspace().ratio ? ActiveWorkspace().ratio : g_settings.master_ratio;
    }

    void TileWorkspace()
    {
        RECT area{};
        if (g_paused || !GetWorkArea(area))
            return;

        for (HWND window : VisibleWindows(2))
            ApplyWindowRect(window, area);

        const auto windows = VisibleWindows(0);
        if (!g_settings.enable_tiling || windows.empty())
            return;

        const int gap = Scale(g_settings.window_gap);
        InflateRect(&area, -gap, -gap);
        if (windows.size() == 1)
        {
            ApplyWindowRect(windows[0], area);
            return;
        }

        // "main" runs from the master to the stack; "cross" is along the stack.
        const bool vertical = ActiveWorkspace().vertical;
        const int main_start = vertical ? area.top : area.left;
        const int main_end = vertical ? area.bottom : area.right;
        const int cross_start = vertical ? area.left : area.top;
        const int cross_end = vertical ? area.right : area.bottom;
        auto make = [vertical](int m0, int c0, int m1, int c1)
        {
            return vertical ? RECT{ c0, m0, c1, m1 } : RECT{ m0, c0, m1, c1 };
        };

        const int split = main_start + (main_end - main_start) * WorkspaceRatio() / 100;
        ApplyWindowRect(windows[0], make(main_start, cross_start, split - gap / 2, cross_end));

        const int count = static_cast<int>(windows.size()) - 1;
        int total_weight = 0;
        for (int i = 1; i <= count; ++i)
            total_weight += g_windows[windows[i]].weight;

        const int usable = cross_end - cross_start - gap * (count - 1);
        int position = cross_start;
        for (int i = 1; i <= count; ++i)
        {
            const int size = usable * g_windows[windows[i]].weight / total_weight;
            const int end = (i == count) ? cross_end : position + size;
            ApplyWindowRect(windows[i], make(split + gap - gap / 2, position, main_end, end));
            position = end + gap;
        }
    }

    // Several events arrive at once when a window opens; lay out once after they settle.
    void ScheduleLayout()
    {
        if (g_bar_window)
            SetTimer(g_bar_window, k_layout_timer_id, k_layout_delay_ms, nullptr);
    }

    void Refresh()
    {
        TileWorkspace();
        UpdateBorder();
        RenderBar();
    }

    void FocusWindow(HWND window)
    {
        SetForegroundWindow(window);
        if (g_windows.count(window))
            ActiveWorkspace().last_focus = window;
        UpdateBorder();
        RenderBar();
    }

    void FocusWorkspace(HWND preferred = nullptr)
    {
        const auto windows = VisibleWindows();
        HWND target = preferred ? preferred : ActiveWorkspace().last_focus;
        if (!Contains(windows, target))
            target = windows.empty() ? GetShellWindow() : windows.front();
        FocusWindow(target);
    }

    void SwitchWorkspace(int index, HWND focus = nullptr)
    {
        if (g_paused || index < 0 || index >= k_workspace_count || index == g_active_workspace)
            return;

        for (HWND window : ActiveWorkspace().windows)
            HideWindowByMod(window);

        g_recent_workspace = g_active_workspace;
        g_active_workspace = index;

        for (HWND window : ActiveWorkspace().windows)
            ShowWindowByMod(window);

        TileWorkspace();
        FocusWorkspace(focus);
    }

    void CycleWorkspace(int step)
    {
        for (int i = 1; i < k_workspace_count; ++i)
        {
            const int index = (g_active_workspace + step * i + k_workspace_count * i) % k_workspace_count;
            if (!g_workspaces[index].windows.empty())
            {
                SwitchWorkspace(index);
                return;
            }
        }
    }

    HWND FocusedWindow()
    {
        HWND foreground = GetForegroundWindow();
        return Contains(ActiveWorkspace().windows, foreground) && !IsIconic(foreground) ? foreground : nullptr;
    }

    // Nearest window in `direction`, favouring ones roughly in line with `from`.
    HWND Neighbor(HWND from, int direction, const std::vector<HWND>& windows)
    {
        RECT origin{};
        GetWindowRect(from, &origin);
        const long ox = (origin.left + origin.right) / 2;
        const long oy = (origin.top + origin.bottom) / 2;

        HWND best = nullptr;
        long best_score = 0;
        for (HWND window : windows)
        {
            RECT rect{};
            if (window == from || !GetWindowRect(window, &rect))
                continue;
            const long dx = (rect.left + rect.right) / 2 - ox;
            const long dy = (rect.top + rect.bottom) / 2 - oy;
            const long along = direction == Left ? -dx : direction == Right ? dx : direction == Up ? -dy : dy;
            const long across = std::abs(direction == Left || direction == Right ? dy : dx);
            const long score = along + 2 * across;
            if (along > 4 && (!best || score < best_score))
            {
                best = window;
                best_score = score;
            }
        }
        return best;
    }

    void FocusDirection(int direction)
    {
        HWND current = FocusedWindow();
        if (!current)
        {
            FocusWorkspace();
            return;
        }
        if (HWND next = Neighbor(current, direction, VisibleWindows()))
            FocusWindow(next);
    }

    void NudgeWindow(HWND window, int dx, int dy, int dw, int dh)
    {
        RECT area{}, rect{};
        if (!GetWorkArea(area) || !GetWindowRect(window, &rect))
            return;
        const int step_x = (area.right - area.left) / 50;
        const int step_y = (area.bottom - area.top) / 50;
        const int width = max<int>(Scale(200), rect.right - rect.left + dw * step_x);
        const int height = max<int>(Scale(120), rect.bottom - rect.top + dh * step_y);
        SetWindowPos(window, nullptr, rect.left + dx * step_x * 2, rect.top + dy * step_y * 2,
            width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void MoveDirection(int direction)
    {
        HWND current = FocusedWindow();
        if (!current || g_windows[current].fullscreen)
            return;

        if (g_windows[current].floating)
        {
            NudgeWindow(current, direction == Left ? -1 : direction == Right ? 1 : 0,
                direction == Up ? -1 : direction == Down ? 1 : 0, 0, 0);
            return;
        }

        if (HWND other = Neighbor(current, direction, VisibleWindows(0)))
        {
            auto& windows = ActiveWorkspace().windows;
            std::iter_swap(std::find(windows.begin(), windows.end(), current),
                           std::find(windows.begin(), windows.end(), other));
            Refresh();
        }
    }

    void Resize(bool width, int sign)
    {
        HWND current = FocusedWindow();
        if (!current || g_windows[current].fullscreen)
            return;

        if (g_windows[current].floating)
        {
            NudgeWindow(current, 0, 0, width ? sign : 0, width ? 0 : sign);
            return;
        }

        const auto windows = VisibleWindows(0);
        if (windows.size() < 2)
            return;

        const bool is_master = current == windows[0];
        if (width != ActiveWorkspace().vertical)
        {
            const int ratio = WorkspaceRatio() + (is_master ? sign : -sign) * 2;
            ActiveWorkspace().ratio = max(15, min(85, ratio));
        }
        else if (!is_master)
        {
            int& weight = g_windows[current].weight;
            weight = max(30, min(400, weight + sign * 10));
        }
        TileWorkspace();
    }

    void CenterFloating(HWND window)
    {
        RECT area{}, rect{};
        if (!GetWorkArea(area) || !GetWindowRect(window, &rect))
            return;

        int width = rect.right - rect.left;
        int height = rect.bottom - rect.top;
        if (GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME)
        {
            width = (area.right - area.left) * 60 / 100;
            height = (area.bottom - area.top) * 70 / 100;
        }
        SetWindowPos(window, HWND_TOP,
            area.left + (area.right - area.left - width) / 2,
            area.top + (area.bottom - area.top - height) / 2,
            width, height, SWP_NOACTIVATE);
    }

    void SetFloating(HWND window, bool floating)
    {
        ManagedWindow& managed = g_windows[window];
        managed.fullscreen = false;
        managed.floating = floating;
        if (floating)
            CenterFloating(window);
        Refresh();
    }

    void CycleFocus()
    {
        HWND current = FocusedWindow();
        const int start = !current ? 2 : g_windows[current].fullscreen ? 2 : g_windows[current].floating ? 1 : 0;
        for (int i = 1; i <= 3; ++i)
        {
            const auto windows = VisibleWindows((start + i) % 3);
            if (!windows.empty())
            {
                SetWindowPos(windows.front(), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                FocusWindow(windows.front());
                return;
            }
        }
    }

    void BuildBindings()
    {
        g_bindings.clear();
        g_resize_bindings.clear();
        auto add = [](UINT modifiers, UINT key, Command command, int argument = 0)
        {
            g_bindings.push_back({ modifiers, key, command, argument });
        };
        const UINT alt = MOD_ALT;
        const UINT shift = MOD_ALT | MOD_SHIFT;

        const struct { UINT letter, arrow; int direction; } directions[] = {
            { 'H', VK_LEFT, Left }, { 'J', VK_DOWN, Down }, { 'K', VK_UP, Up }, { 'L', VK_RIGHT, Right } };
        for (const auto& d : directions)
        {
            for (UINT key : { d.letter, d.arrow })
            {
                add(alt, key, Command::Focus, d.direction);
                add(shift, key, Command::Move, d.direction);
                const bool width = d.direction == Left || d.direction == Right;
                const int sign = (d.direction == Right || d.direction == Up) ? 1 : -1;
                g_resize_bindings.push_back({ 0, key, width ? Command::Width : Command::Height, sign });
            }
        }
        g_resize_bindings.push_back({ 0, VK_ESCAPE, Command::ResizeMode, 0 });
        g_resize_bindings.push_back({ 0, VK_RETURN, Command::ResizeMode, 0 });

        add(alt, 'U', Command::Width, -1);
        add(alt, 'P', Command::Width, 1);
        add(alt, 'I', Command::Height, -1);
        add(alt, 'O', Command::Height, 1);
        add(alt, 'R', Command::ResizeMode);
        add(alt, 'V', Command::Direction);
        add(alt, VK_SPACE, Command::CycleFocus);
        add(shift, VK_SPACE, Command::Floating);
        add(alt, 'T', Command::Tiling);
        add(alt, 'F', Command::Fullscreen);
        add(alt, 'M', Command::Minimize);
        add(shift, 'Q', Command::Close);
        add(shift, 'E', Command::Exit);
        add(shift, 'R', Command::Reload);
        add(shift, 'W', Command::Redraw);
        add(shift, 'P', Command::Pause);
        add(alt, VK_RETURN, Command::Terminal);
        add(alt, 'A', Command::PreviousWorkspace);
        add(alt, 'S', Command::NextWorkspace);
        add(alt, 'D', Command::RecentWorkspace);
        for (int i = 0; i < k_workspace_count; ++i)
        {
            add(alt, '1' + i, Command::Workspace, i);
            add(shift, '1' + i, Command::MoveToWorkspace, i);
        }
    }

    void RegisterBinding(int id, const Binding& binding)
    {
        const bool repeats = binding.command == Command::Width || binding.command == Command::Height;
        const UINT modifiers = binding.modifiers | (repeats ? 0 : MOD_NOREPEAT);
        if (!RegisterHotKey(g_bar_window, id, modifiers, binding.key))
            Wh_Log(L"Shortcut with key 0x%X is taken by another app (error %lu)", binding.key, GetLastError());
    }

    void RegisterDesktopHotkeys(bool pause_only = false)
    {
        for (int i = 0; i < static_cast<int>(g_bindings.size()); ++i)
        {
            if (!pause_only || g_bindings[i].command == Command::Pause)
                RegisterBinding(i + 1, g_bindings[i]);
        }
    }

    void UnregisterDesktopHotkeys()
    {
        for (int i = 0; i < static_cast<int>(g_bindings.size()); ++i)
            UnregisterHotKey(g_bar_window, i + 1);
        for (int i = 0; i < static_cast<int>(g_resize_bindings.size()); ++i)
            UnregisterHotKey(g_bar_window, k_resize_id_base + i);
    }

    void SetResizeMode(bool enabled)
    {
        if (enabled == g_resize_mode)
            return;
        g_resize_mode = enabled;
        for (int i = 0; i < static_cast<int>(g_resize_bindings.size()); ++i)
        {
            if (enabled)
                RegisterBinding(k_resize_id_base + i, g_resize_bindings[i]);
            else
                UnregisterHotKey(g_bar_window, k_resize_id_base + i);
        }
        RenderBar();
    }

    void TogglePause()
    {
        SetResizeMode(false);
        g_paused = !g_paused;
        UnregisterDesktopHotkeys();
        RegisterDesktopHotkeys(g_paused);
        if (!g_paused)
            EnumWindows(EnumWindowsForScan, 0);
        Refresh();
    }

    void OpenTerminal()
    {
        wchar_t home[MAX_PATH]{};
        GetEnvironmentVariableW(L"USERPROFILE", home, ARRAYSIZE(home));
        const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open",
            g_settings.terminal.c_str(), nullptr, home, SW_SHOWNORMAL));
        if (result <= 32)
            ShellExecuteW(nullptr, L"open", L"cmd.exe", nullptr, home, SW_SHOWNORMAL);
    }

    void CloseForeground()
    {
        HWND window = GetForegroundWindow();
        if (!window || window == GetShellWindow() || window == g_bar_window)
            return;

        wchar_t class_name[64]{};
        GetClassNameW(window, class_name, ARRAYSIZE(class_name));
        for (const wchar_t* shell : { L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd" })
        {
            if (wcscmp(class_name, shell) == 0)
                return;
        }
        PostMessageW(window, WM_SYSCOMMAND, SC_CLOSE, 0);
    }

    bool Launch(const wchar_t* target)
    {
        return reinterpret_cast<INT_PTR>(
            ShellExecuteW(nullptr, L"open", target, nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    }

    void OpenBrowser()
    {
        std::wstring browser = g_settings.browser;
        if (browser.empty())
        {
            wchar_t path[MAX_PATH]{};
            DWORD size = ARRAYSIZE(path);
            if (SUCCEEDED(AssocQueryStringW(ASSOCF_IS_PROTOCOL, ASSOCSTR_EXECUTABLE,
                    L"https", L"open", path, &size)))
                browser = path;
        }
        // Opening a web address always reaches the default browser.
        if (browser.empty() || !Launch(browser.c_str()))
            Launch(L"https://www.google.com");
    }

    bool IsKeyHeld(int key)
    {
        return (GetAsyncKeyState(key) & 0x8000) != 0;
    }

    // Windows reserves Win+Q and Win+B, so RegisterHotKey can't take them.
    LRESULT CALLBACK KeyboardProc(int code, WPARAM wparam, LPARAM lparam)
    {
        static bool swallowed[256]{};
        if (code == HC_ACTION)
        {
            const DWORD key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lparam)->vkCode;
            if (key == 'Q' || key == 'B')
            {
                const bool down = wparam == WM_KEYDOWN || wparam == WM_SYSKEYDOWN;
                const bool win = IsKeyHeld(VK_LWIN) || IsKeyHeld(VK_RWIN);
                if (!down && swallowed[key])
                {
                    swallowed[key] = false;
                    return 1;
                }
                if (down && swallowed[key] && win)
                    return 1;  // auto-repeat
                if (down && win && g_win_shortcuts && !g_paused && !IsKeyHeld(VK_CONTROL) &&
                    !IsKeyHeld(VK_MENU) && !IsKeyHeld(VK_SHIFT))
                {
                    swallowed[key] = true;
                    // An unused key press stops Start from opening when Win is released.
                    INPUT inputs[2]{};
                    inputs[0].type = inputs[1].type = INPUT_KEYBOARD;
                    inputs[0].ki.wVk = inputs[1].ki.wVk = k_unassigned_key;
                    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
                    SendInput(2, inputs, sizeof(INPUT));
                    if (g_bar_window)
                        PostMessageW(g_bar_window, k_message_win_key, key, 0);
                    return 1;
                }
                if (down)
                    swallowed[key] = false;
            }
        }
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }

    // The hook gets its own thread so window operations can never delay typing.
    DWORD WINAPI KeyboardThreadProc(void*)
    {
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, GetModuleHandleW(nullptr), 0);
        if (!hook)
        {
            Wh_Log(L"Keyboard hook failed (error %lu)", GetLastError());
            return 1;
        }

        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0)
            DispatchMessageW(&message);

        UnhookWindowsHookEx(hook);
        return 0;
    }

    void Execute(const Binding& binding)
    {
        HWND current = FocusedWindow();
        switch (binding.command)
        {
        case Command::Focus: FocusDirection(binding.argument); break;
        case Command::Move: MoveDirection(binding.argument); break;
        case Command::Width: Resize(true, binding.argument); break;
        case Command::Height: Resize(false, binding.argument); break;
        case Command::ResizeMode: SetResizeMode(!g_resize_mode); break;
        case Command::Direction:
            ActiveWorkspace().vertical = !ActiveWorkspace().vertical;
            Refresh();
            break;
        case Command::CycleFocus: CycleFocus(); break;
        case Command::Floating:
            if (current) SetFloating(current, !g_windows[current].floating);
            break;
        case Command::Tiling:
            if (current)
                SetFloating(current, !g_windows[current].floating && !g_windows[current].fullscreen);
            break;
        case Command::Fullscreen:
            if (current)
            {
                g_windows[current].fullscreen = !g_windows[current].fullscreen;
                SetWindowPos(current, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                Refresh();
            }
            break;
        case Command::Minimize:
            if (current)
            {
                ShowWindow(current, SW_MINIMIZE);
                FocusWorkspace();
                ScheduleLayout();
            }
            break;
        case Command::Close:
            CloseForeground();
            break;
        case Command::Exit:
            g_exit_requested = true;
            PostMessageW(g_bar_window, WM_CLOSE, 0, 0);
            break;
        case Command::Reload: PostMessageW(g_bar_window, k_message_settings, 0, 0); break;
        case Command::Redraw: Refresh(); break;
        case Command::Pause: TogglePause(); break;
        case Command::Terminal: OpenTerminal(); break;
        case Command::Workspace: SwitchWorkspace(binding.argument); break;
        case Command::MoveToWorkspace:
            if (current && binding.argument != g_active_workspace)
            {
                Erase(ActiveWorkspace().windows, current);
                g_workspaces[binding.argument].windows.push_back(current);
                SwitchWorkspace(binding.argument, current);
            }
            break;
        case Command::PreviousWorkspace: CycleWorkspace(-1); break;
        case Command::NextWorkspace: CycleWorkspace(1); break;
        case Command::RecentWorkspace: SwitchWorkspace(g_recent_workspace); break;
        }
    }

    void RemoveAppBar()
    {
        if (!g_appbar_registered)
            return;

        APPBARDATA data{};
        data.cbSize = sizeof(data);
        data.hWnd = g_bar_window;
        SHAppBarMessage(ABM_REMOVE, &data);
        g_appbar_registered = false;
    }

    // Registers the bar as an AppBar so maximized windows don't cover it.
    void PositionBar()
    {
        if (!g_settings.enable_bar)
        {
            RemoveAppBar();
            ShowWindow(g_bar_window, SW_HIDE);
            return;
        }

        APPBARDATA data{};
        data.cbSize = sizeof(data);
        data.hWnd = g_bar_window;
        data.uCallbackMessage = k_message_appbar;
        if (!g_appbar_registered)
            g_appbar_registered = SHAppBarMessage(ABM_NEW, &data) != 0;

        const int height = Scale(g_settings.bar_height);
        data.uEdge = ABE_TOP;
        data.rc = RECT{ 0, 0, GetSystemMetrics(SM_CXSCREEN), height };
        if (g_appbar_registered)
        {
            SHAppBarMessage(ABM_QUERYPOS, &data);
            data.rc.bottom = data.rc.top + height;
            SHAppBarMessage(ABM_SETPOS, &data);
        }

        SetWindowPos(g_bar_window, HWND_TOPMOST, data.rc.left, data.rc.top,
            data.rc.right - data.rc.left, data.rc.bottom - data.rc.top,
            SWP_NOACTIVATE | SWP_SHOWWINDOW);
        g_drawn_state = {};  // the window may have changed, so draw again
        RenderBar();
    }

    ULONGLONG FileTimeToUInt64(const FILETIME& value)
    {
        return (static_cast<ULONGLONG>(value.dwHighDateTime) << 32) | value.dwLowDateTime;
    }

    void UpdateCpuUsage()
    {
        FILETIME idle{}, kernel{}, user{};
        if (!GetSystemTimes(&idle, &kernel, &user))
            return;

        if (g_previous_kernel.dwLowDateTime || g_previous_kernel.dwHighDateTime)
        {
            const ULONGLONG idle_delta = FileTimeToUInt64(idle) - FileTimeToUInt64(g_previous_idle);
            const ULONGLONG total =
                FileTimeToUInt64(kernel) - FileTimeToUInt64(g_previous_kernel) +
                FileTimeToUInt64(user) - FileTimeToUInt64(g_previous_user);
            if (total > 0 && total >= idle_delta)
                g_cpu_usage = static_cast<int>((total - idle_delta) * 100 / total);
        }

        g_previous_idle = idle;
        g_previous_kernel = kernel;
        g_previous_user = user;
    }

    Gdiplus::Color Argb(BYTE alpha, COLORREF color)
    {
        return Gdiplus::Color(alpha, GetRValue(color), GetGValue(color), GetBValue(color));
    }

    constexpr COLORREF k_pill_color = RGB(22, 22, 30);
    constexpr COLORREF k_text_color = RGB(232, 234, 242);
    constexpr COLORREF k_dim_color = RGB(135, 140, 165);

    void FillRounded(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, Gdiplus::Color color)
    {
        const float d = min(rect.Height, rect.Width);
        Gdiplus::GraphicsPath path;
        path.AddArc(rect.X, rect.Y, d, d, 90.0f, 180.0f);
        path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.0f, 180.0f);
        path.CloseFigure();
        Gdiplus::SolidBrush brush(color);
        graphics.FillPath(&brush, &path);
    }

    float TextWidth(Gdiplus::Graphics& graphics, const Gdiplus::Font& font, const std::wstring& text)
    {
        Gdiplus::RectF bounds;
        graphics.MeasureString(text.c_str(), -1, &font, Gdiplus::PointF(0, 0),
            Gdiplus::StringFormat::GenericTypographic(), &bounds);
        return bounds.Width + 2.0f;
    }

    void DrawLabel(Gdiplus::Graphics& graphics, const Gdiplus::Font& font, const std::wstring& text,
        const Gdiplus::RectF& rect, COLORREF color, Gdiplus::StringAlignment alignment)
    {
        Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
        format.SetAlignment(alignment);
        format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        Gdiplus::SolidBrush brush(Argb(255, color));
        graphics.DrawString(text.c_str(), -1, &font, rect, &format, &brush);
    }

    void AddHitArea(const Gdiplus::RectF& rect, int id)
    {
        g_hit_areas.push_back({ RECT{ static_cast<LONG>(rect.X), static_cast<LONG>(rect.Y),
            static_cast<LONG>(rect.X + rect.Width), static_cast<LONG>(rect.Y + rect.Height) }, id });
    }

    BarState CollectBarState(int width, int height)
    {
        BarState state;
        state.width = width;
        state.height = height;
        state.text_size = Scale(13);
        state.opacity = g_settings.bar_opacity;
        state.accent = g_settings.accent;
        state.active = g_active_workspace;
        for (int i = 0; i < k_workspace_count; ++i)
        {
            if (!g_workspaces[i].windows.empty())
                state.occupied |= 1u << i;
        }
        state.vertical = ActiveWorkspace().vertical;
        state.paused = g_paused;
        state.resizing = g_resize_mode;

        HWND foreground = GetForegroundWindow();
        if (g_windows.count(foreground))
        {
            wchar_t title[256]{};
            GetWindowTextW(foreground, title, ARRAYSIZE(title));
            state.title = title;
        }

        SYSTEMTIME now{};
        GetLocalTime(&now);
        wchar_t date[64]{};
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &now, L"ddd d MMM", date, ARRAYSIZE(date), nullptr);
        state.date = date;
        wchar_t clock[16]{};
        swprintf_s(clock, L"%02u:%02u", now.wHour, now.wMinute);
        state.clock = clock;

        DWORD flags = 0;
        state.online = InternetGetConnectedState(&flags, 0) != FALSE;
        SYSTEM_POWER_STATUS power{};
        if (GetSystemPowerStatus(&power) && !(power.BatteryFlag & 128) && power.BatteryLifePercent <= 100)
        {
            state.battery = power.BatteryLifePercent;
            state.charging = power.ACLineStatus == 1;
        }
        state.cpu = g_cpu_usage;
        MEMORYSTATUSEX memory{};
        memory.dwLength = sizeof(memory);
        GlobalMemoryStatusEx(&memory);
        state.ram = static_cast<int>(memory.dwMemoryLoad);
        return state;
    }

    void DrawWidgets(Gdiplus::Graphics& graphics, const BarState& state)
    {
        const int width = state.width;
        const int height = state.height;
        Gdiplus::FontFamily variable(L"Segoe UI Variable Text");
        Gdiplus::FontFamily classic(L"Segoe UI");
        const Gdiplus::FontFamily* family = variable.IsAvailable() ? &variable
            : classic.IsAvailable() ? &classic : Gdiplus::FontFamily::GenericSansSerif();
        const float size = static_cast<float>(state.text_size);
        Gdiplus::Font font(family, size, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font bold(family, size, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        const float margin = static_cast<float>(Scale(8));
        const float top = static_cast<float>(Scale(5));
        const float pill = static_cast<float>(height) - 2 * top;
        const float pad = static_cast<float>(Scale(14));
        const Gdiplus::Color pill_color = Argb(215, k_pill_color);
        g_hit_areas.clear();

        // Workspaces
        const float item = static_cast<float>(Scale(26));
        const float inset = static_cast<float>(Scale(3));
        const Gdiplus::RectF spaces(margin, top, item * k_workspace_count + 2 * inset, pill);
        FillRounded(graphics, spaces, pill_color);
        for (int i = 0; i < k_workspace_count; ++i)
        {
            const Gdiplus::RectF cell(spaces.X + inset + item * i, top + inset, item, pill - 2 * inset);
            const bool active = i == state.active;
            const bool occupied = (state.occupied & (1u << i)) != 0;
            if (active)
                FillRounded(graphics, cell, Argb(255, g_settings.accent));
            DrawLabel(graphics, active || occupied ? bold : font, std::to_wstring(i + 1), cell,
                active ? k_pill_color : occupied ? k_text_color : k_dim_color, Gdiplus::StringAlignmentCenter);
            AddHitArea(cell, i);
        }

        // Date and time, centred
        const std::wstring& date = state.date;
        const std::wstring& clock = state.clock;
        const float date_width = TextWidth(graphics, font, date);
        const float clock_width = TextWidth(graphics, bold, clock);
        const float time_width = date_width + clock_width + pad * 3;
        const Gdiplus::RectF time_pill((width - time_width) / 2.0f, top, time_width, pill);
        FillRounded(graphics, time_pill, pill_color);
        DrawLabel(graphics, font, date, Gdiplus::RectF(time_pill.X + pad, top, date_width, pill),
            k_dim_color, Gdiplus::StringAlignmentNear);
        DrawLabel(graphics, bold, clock,
            Gdiplus::RectF(time_pill.X + pad * 2 + date_width, top, clock_width, pill),
            k_text_color, Gdiplus::StringAlignmentNear);

        // Status widgets, right aligned
        std::vector<std::pair<std::wstring, std::wstring>> stats;
        stats.push_back({ L"NET", state.online ? L"Online" : L"Offline" });
        if (state.battery >= 0)
            stats.push_back({ state.charging ? L"CHG" : L"BAT", std::to_wstring(state.battery) + L"%" });
        stats.push_back({ L"CPU", std::to_wstring(state.cpu) + L"%" });
        stats.push_back({ L"RAM", std::to_wstring(state.ram) + L"%" });

        const float label_gap = static_cast<float>(Scale(5));
        float stats_width = pad;
        for (const auto& [label, value] : stats)
            stats_width += TextWidth(graphics, font, label) + label_gap + TextWidth(graphics, bold, value) + pad;

        float right = width - margin;
        const Gdiplus::RectF stats_pill(right - stats_width, top, stats_width, pill);
        FillRounded(graphics, stats_pill, pill_color);
        float x = stats_pill.X + pad;
        for (const auto& [label, value] : stats)
        {
            const float label_width = TextWidth(graphics, font, label);
            const float value_width = TextWidth(graphics, bold, value);
            DrawLabel(graphics, font, label, Gdiplus::RectF(x, top, label_width, pill),
                k_dim_color, Gdiplus::StringAlignmentNear);
            x += label_width + label_gap;
            DrawLabel(graphics, bold, value, Gdiplus::RectF(x, top, value_width, pill),
                k_text_color, Gdiplus::StringAlignmentNear);
            x += value_width + pad;
        }
        right = stats_pill.X - margin;

        // Layout direction button
        const std::wstring layout = state.vertical ? L"\u2195" : L"\u2194";
        const Gdiplus::RectF layout_pill(right - pill - pad, top, pill + pad, pill);
        FillRounded(graphics, layout_pill, pill_color);
        DrawLabel(graphics, bold, layout, layout_pill, g_settings.accent, Gdiplus::StringAlignmentCenter);
        AddHitArea(layout_pill, k_hit_direction);
        right = layout_pill.X - margin;

        if (state.paused || state.resizing)
        {
            const std::wstring mode = state.paused ? L"PAUSED" : L"RESIZE";
            const float mode_width = TextWidth(graphics, bold, mode) + pad * 2;
            const Gdiplus::RectF mode_pill(right - mode_width, top, mode_width, pill);
            FillRounded(graphics, mode_pill, Argb(255, g_settings.accent));
            DrawLabel(graphics, bold, mode, mode_pill, k_pill_color, Gdiplus::StringAlignmentCenter);
            AddHitArea(mode_pill, k_hit_mode);
        }

        // Focused window title, between the workspaces and the clock
        const float title_x = spaces.X + spaces.Width + margin;
        const float available = time_pill.X - margin - title_x;
        if (!state.title.empty() && available > Scale(80))
        {
            const float title_width = min(available, TextWidth(graphics, font, state.title) + pad * 2);
            const Gdiplus::RectF title_pill(title_x, top, title_width, pill);
            FillRounded(graphics, title_pill, pill_color);
            DrawLabel(graphics, font, state.title, Gdiplus::RectF(title_x + pad, top, title_width - pad * 2, pill),
                k_text_color, Gdiplus::StringAlignmentNear);
        }
    }

    // Title changes are frequent system-wide, so only listen to the focused app.
    void WatchTitle()
    {
        HWND foreground = GetForegroundWindow();
        DWORD process_id = 0;
        if (g_windows.count(foreground))
            GetWindowThreadProcessId(foreground, &process_id);
        if (process_id == g_title_process)
            return;

        if (g_title_hook)
            UnhookWinEvent(g_title_hook);
        g_title_hook = process_id ? SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE,
            nullptr, WinEventCallback, process_id, 0, WINEVENT_OUTOFCONTEXT) : nullptr;
        g_title_process = process_id;
    }

    // Draws the bar into a 32-bit bitmap and shows it with per-pixel transparency.
    void RenderBar()
    {
        RECT window{};
        if (!g_bar_window || !g_settings.enable_bar || !GetWindowRect(g_bar_window, &window))
            return;
        const int width = window.right - window.left;
        const int height = window.bottom - window.top;
        if (width <= 0 || height <= 0)
            return;

        WatchTitle();
        const BarState state = CollectBarState(width, height);
        if (state == g_drawn_state)
            return;

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;

        HDC screen = GetDC(nullptr);
        HDC memory = CreateCompatibleDC(screen);
        void* bits = nullptr;
        HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bitmap)
        {
            HGDIOBJ previous = SelectObject(memory, bitmap);
            {
                Gdiplus::Bitmap surface(width, height, width * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
                Gdiplus::Graphics graphics(&surface);
                graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
                graphics.Clear(Argb(static_cast<BYTE>(g_settings.bar_opacity * 255 / 100), k_pill_color));
                DrawWidgets(graphics, state);
            }

            SIZE size{ width, height };
            POINT source{ 0, 0 };
            BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            if (UpdateLayeredWindow(g_bar_window, screen, nullptr, &size, memory, &source, 0, &blend, ULW_ALPHA))
                g_drawn_state = state;
            SelectObject(memory, previous);
            DeleteObject(bitmap);
        }
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
    }

    void HandleClick(POINT point)
    {
        for (const auto& [rect, id] : g_hit_areas)
        {
            if (!PtInRect(&rect, point))
                continue;
            if (id == k_hit_mode)
                g_paused ? TogglePause() : SetResizeMode(false);
            else if (id == k_hit_direction && !g_paused)
                Execute({ 0, 0, Command::Direction, 0 });
            else if (id < k_workspace_count)
                SwitchWorkspace(id);
            return;
        }
    }

    std::wstring ReadString(const wchar_t* name)
    {
        PCWSTR value = Wh_GetStringSetting(name);
        std::wstring result = value;
        Wh_FreeStringSetting(value);
        return result;
    }

    void LoadSettings()
    {
        g_settings.enable_tiling = Wh_GetIntSetting(L"enableTiling") != 0;
        g_settings.enable_bar = Wh_GetIntSetting(L"enableBar") != 0;
        g_settings.focus_border = Wh_GetIntSetting(L"focusBorder") != 0;
        g_settings.master_ratio = max(35, min(75, Wh_GetIntSetting(L"masterRatio")));
        g_settings.window_gap = max(0, min(40, Wh_GetIntSetting(L"windowGap")));
        g_settings.bar_height = max(30, min(64, Wh_GetIntSetting(L"barHeight")));
        g_settings.bar_opacity = max(0, min(100, Wh_GetIntSetting(L"barOpacity")));

        unsigned r = 0x7A, g = 0xA2, b = 0xF7, parsed_r = 0, parsed_g = 0, parsed_b = 0;
        if (swscanf(ReadString(L"accentColor").c_str(), L"#%2x%2x%2x", &parsed_r, &parsed_g, &parsed_b) == 3)
        {
            r = parsed_r;
            g = parsed_g;
            b = parsed_b;
        }
        g_settings.accent = RGB(r, g, b);

        g_settings.terminal = ReadString(L"terminal");
        if (g_settings.terminal.empty())
            g_settings.terminal = L"wt.exe";

        g_win_shortcuts = Wh_GetIntSetting(L"winShortcuts") != 0;
        g_settings.browser = ReadString(L"browser");

        g_rules.clear();
        for (int i = 0; i < 64; ++i)
        {
            PCWSTR match = Wh_GetStringSetting(L"rules[%d].match", i);
            Rule rule;
            rule.match = match;
            Wh_FreeStringSetting(match);
            if (rule.match.empty())
                break;

            PCWSTR by = Wh_GetStringSetting(L"rules[%d].by", i);
            if (wcscmp(by, L"class") == 0)
                rule.by = MatchBy::Class;
            else if (wcscmp(by, L"title") == 0)
                rule.by = MatchBy::Title;
            Wh_FreeStringSetting(by);

            PCWSTR action = Wh_GetStringSetting(L"rules[%d].action", i);
            if (wcscmp(action, L"ignore") == 0)
                rule.ignore = true;
            else if (wcsncmp(action, L"workspace", 9) == 0 && action[9] >= L'1' && action[9] <= L'9')
                rule.workspace = action[9] - L'1';
            else
                rule.floating = true;
            Wh_FreeStringSetting(action);

            g_rules.push_back(rule);
        }
    }

    LRESULT CALLBACK BarWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
    {
        if (g_taskbar_created_message && message == g_taskbar_created_message)
        {
            // Explorer restarted and forgot the AppBar.
            g_appbar_registered = false;
            PositionBar();
            return 0;
        }

        switch (message)
        {
        case WM_TIMER:
            if (wparam == k_clock_timer_id)
            {
                UpdateCpuUsage();
                RenderBar();
            }
            else if (wparam == k_layout_timer_id)
            {
                KillTimer(window, k_layout_timer_id);
                Refresh();
            }
            return 0;

        case WM_HOTKEY:
        {
            const int id = static_cast<int>(wparam);
            const int resize_index = id - k_resize_id_base;
            if (resize_index >= 0 && resize_index < static_cast<int>(g_resize_bindings.size()))
                Execute(g_resize_bindings[resize_index]);
            else if (id >= 1 && id <= static_cast<int>(g_bindings.size()))
                Execute(g_bindings[id - 1]);
            return 0;
        }

        case k_message_win_key:
            if (wparam == 'Q')
                CloseForeground();
            else
                OpenBrowser();
            return 0;

        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_LBUTTONUP:
            HandleClick(POINT{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) });
            return 0;

        case WM_MOUSEWHEEL:
            CycleWorkspace(GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? -1 : 1);
            return 0;

        case k_message_settings:
            LoadSettings();
            RemoveAppBar();
            PositionBar();
            ScheduleLayout();
            return 0;

        case k_message_appbar:
            if (wparam == ABN_POSCHANGED)
                PositionBar();
            else if (wparam == ABN_FULLSCREENAPP)
                SetWindowPos(window, lparam ? HWND_BOTTOM : HWND_TOPMOST, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            return 0;

        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            PositionBar();
            ScheduleLayout();
            return 0;

        case WM_SETTINGCHANGE:
            if (wparam == SPI_SETWORKAREA)
                ScheduleLayout();
            return 0;

        case WM_CLOSE:
            DestroyWindow(window);
            return 0;

        case WM_DESTROY:
            KillTimer(window, k_clock_timer_id);
            KillTimer(window, k_layout_timer_id);
            UnregisterDesktopHotkeys();
            RemoveAppBar();
            g_bar_window = nullptr;
            PostQuitMessage(0);
            return 0;
        }

        return DefWindowProcW(window, message, wparam, lparam);
    }

    void CALLBACK WinEventCallback(HWINEVENTHOOK, DWORD event, HWND window,
        LONG object_id, LONG child_id, DWORD, DWORD)
    {
        if (object_id != OBJID_WINDOW || child_id != CHILDID_SELF || !window)
            return;

        const int workspace = FindWorkspace(window);
        if (event == EVENT_OBJECT_NAMECHANGE)
        {
            if (window == GetForegroundWindow())
                RenderBar();
            return;
        }
        if (event == EVENT_OBJECT_DESTROY)
        {
            if (workspace >= 0)
            {
                RemoveWindow(window);
                ScheduleLayout();
            }
            return;
        }
        if (g_paused)
        {
            if (event == EVENT_SYSTEM_FOREGROUND)
                RenderBar();
            return;
        }

        switch (event)
        {
        case EVENT_OBJECT_HIDE:
            // The app hid its own window (for example, closed to the tray).
            if (workspace < 0 || Contains(g_hidden_by_mod, window) || IsWindowVisible(window))
                return;
            RemoveWindow(window);
            break;

        case EVENT_OBJECT_SHOW:
        case EVENT_OBJECT_UNCLOAKED:
        case EVENT_SYSTEM_FOREGROUND:
        case EVENT_SYSTEM_MINIMIZEEND:
            if (workspace < 0 && AddWindow(window))
                break;
            if (workspace >= 0 && workspace != g_active_workspace && IsWindowVisible(window) &&
                (event == EVENT_OBJECT_SHOW || event == EVENT_SYSTEM_FOREGROUND))
            {
                // Something brought back a window from another workspace; follow it.
                SwitchWorkspace(workspace, window);
                return;
            }
            if (event == EVENT_SYSTEM_FOREGROUND)
            {
                if (workspace == g_active_workspace)
                    ActiveWorkspace().last_focus = window;
                UpdateBorder();
                RenderBar();
                return;
            }
            if (workspace < 0)
                return;
            break;

        case EVENT_SYSTEM_MINIMIZESTART:
        case EVENT_SYSTEM_MOVESIZEEND:
        case EVENT_OBJECT_CLOAKED:
            if (workspace < 0)
                return;
            break;

        default:
            return;
        }

        ScheduleLayout();
    }

    DWORD WINAPI DesktopThreadProc(void*)
    {
        // Use real pixel coordinates on scaled displays.
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

        // Ensure this thread owns a message queue before shutdown can post WM_QUIT.
        MSG message{};
        PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

        Gdiplus::GdiplusStartupInput startup_input;
        ULONG_PTR gdiplus_token = 0;
        if (Gdiplus::GdiplusStartup(&gdiplus_token, &startup_input, nullptr) != Gdiplus::Ok)
        {
            Wh_Log(L"GdiplusStartup failed");
            return 1;
        }

        LoadSettings();
        BuildBindings();

        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = BarWindowProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.lpszClassName = k_window_class;
        RegisterClassExW(&window_class);

        g_taskbar_created_message = RegisterWindowMessageW(L"TaskbarCreated");

        // Always created (hidden if the bar is off): it also receives hotkeys and timers.
        g_bar_window = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            k_window_class, k_window_title, WS_POPUP,
            0, 0, 0, 0, nullptr, nullptr, window_class.hInstance, nullptr);
        if (!g_bar_window)
        {
            Wh_Log(L"CreateWindowEx failed (error %lu)", GetLastError());
            Gdiplus::GdiplusShutdown(gdiplus_token);
            return 1;
        }

        RegisterDesktopHotkeys();
        PositionBar();
        SetTimer(g_bar_window, k_clock_timer_id, 1000, nullptr);

        EnumWindows(RecoverHiddenWindow, 0);
        EnumWindows(EnumWindowsForScan, 0);

        const struct { DWORD first, last; } ranges[] = {
            { EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND },
            { EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND },
            { EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND },
            { EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE },  // includes SHOW
            { EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED },
        };
        std::vector<HWINEVENTHOOK> hooks;
        for (const auto& range : ranges)
        {
            HWINEVENTHOOK hook = SetWinEventHook(range.first, range.last, nullptr, WinEventCallback,
                0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
            if (hook)
                hooks.push_back(hook);
        }

        ScheduleLayout();

        DWORD keyboard_thread_id = 0;
        HANDLE keyboard_thread = CreateThread(nullptr, 0, KeyboardThreadProc, nullptr, 0, &keyboard_thread_id);

        while (GetMessageW(&message, nullptr, 0, 0) > 0)
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        if (keyboard_thread)
        {
            // Retry in case the thread has no message queue yet.
            while (!PostThreadMessageW(keyboard_thread_id, WM_QUIT, 0, 0) &&
                   WaitForSingleObject(keyboard_thread, 10) == WAIT_TIMEOUT)
            {
            }
            WaitForSingleObject(keyboard_thread, 2000);
            CloseHandle(keyboard_thread);
        }
        for (HWINEVENTHOOK hook : hooks)
            UnhookWinEvent(hook);
        if (g_title_hook)
            UnhookWinEvent(g_title_hook);
        if (g_bar_window)
            DestroyWindow(g_bar_window);
        RestoreOriginalWindows();
        Gdiplus::GdiplusShutdown(gdiplus_token);
        if (g_exit_requested)
            ExitProcess(0);
        return 0;
    }
}

BOOL WhTool_ModInit()
{
    Wh_Log(L"Native Desktop Lite: initializing");
    g_main_thread = CreateThread(nullptr, 0, DesktopThreadProc, nullptr, 0, &g_main_thread_id);
    if (!g_main_thread)
    {
        Wh_Log(L"Native Desktop Lite: failed to create desktop thread");
        return FALSE;
    }
    return TRUE;
}

void WhTool_ModSettingsChanged()
{
    // Settings are reloaded on the desktop thread, which owns the data.
    if (g_bar_window)
        PostMessageW(g_bar_window, k_message_settings, 0, 0);
}

void WhTool_ModUninit()
{
    Wh_Log(L"Native Desktop Lite: shutting down");
    if (g_bar_window)
        PostMessageW(g_bar_window, WM_CLOSE, 0, 0);
    else if (g_main_thread_id)
        PostThreadMessageW(g_main_thread_id, WM_QUIT, 0, 0);

    if (g_main_thread)
    {
        WaitForSingleObject(g_main_thread, 5000);
        CloseHandle(g_main_thread);
        g_main_thread = nullptr;
    }

    if (g_tool_mutex)
    {
        CloseHandle(g_tool_mutex);
        g_tool_mutex = nullptr;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Windhawk 1.7.3 tool-mod launcher. Keep this block intact when possible.

bool g_isToolModProcessLauncher;

void WINAPI EntryPoint_Hook()
{
    Wh_Log(L"Native Desktop Lite: tool process entry point");
    ExitThread(0);
}

BOOL Wh_ModInit()
{
    DWORD session_id = 0;
    if (ProcessIdToSessionId(GetCurrentProcessId(), &session_id) && session_id == 0)
        return FALSE;

    bool is_excluded = false;
    bool is_tool_mod_process = false;
    bool is_current_tool_mod_process = false;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
    {
        Wh_Log(L"Native Desktop Lite: CommandLineToArgvW failed");
        return FALSE;
    }

    for (int i = 1; i < argc; ++i)
    {
        if (wcscmp(argv[i], L"-service") == 0 ||
            wcscmp(argv[i], L"-service-start") == 0 ||
            wcscmp(argv[i], L"-service-stop") == 0)
        {
            is_excluded = true;
            break;
        }
    }

    for (int i = 1; i < argc - 1; ++i)
    {
        if (wcscmp(argv[i], L"-tool-mod") == 0)
        {
            is_tool_mod_process = true;
            if (wcscmp(argv[i + 1], WH_MOD_ID) == 0)
                is_current_tool_mod_process = true;
            break;
        }
    }

    LocalFree(argv);
    if (is_excluded)
        return FALSE;

    if (is_current_tool_mod_process)
    {
        g_tool_mutex = CreateMutexW(nullptr, TRUE, L"windhawk-tool-mod_" WH_MOD_ID);
        if (!g_tool_mutex)
        {
            Wh_Log(L"Native Desktop Lite: CreateMutex failed");
            ExitProcess(1);
        }

        if (GetLastError() == ERROR_ALREADY_EXISTS)
        {
            Wh_Log(L"Native Desktop Lite: tool process already running");
            ExitProcess(1);
        }

        if (!WhTool_ModInit())
            ExitProcess(1);

        auto* dos_header = reinterpret_cast<IMAGE_DOS_HEADER*>(GetModuleHandleW(nullptr));
        auto* nt_headers = reinterpret_cast<IMAGE_NT_HEADERS*>(
            reinterpret_cast<BYTE*>(dos_header) + dos_header->e_lfanew);
        void* entry_point = reinterpret_cast<BYTE*>(dos_header) +
            nt_headers->OptionalHeader.AddressOfEntryPoint;

        Wh_SetFunctionHook(entry_point, reinterpret_cast<void*>(EntryPoint_Hook), nullptr);
        return TRUE;
    }

    if (is_tool_mod_process)
        return FALSE;

    g_isToolModProcessLauncher = true;
    return TRUE;
}

void Wh_ModAfterInit()
{
    if (!g_isToolModProcessLauncher)
        return;

    WCHAR current_process_path[MAX_PATH]{};
    DWORD path_length = GetModuleFileNameW(nullptr, current_process_path, ARRAYSIZE(current_process_path));
    if (path_length == 0 || path_length >= ARRAYSIZE(current_process_path))
    {
        Wh_Log(L"Native Desktop Lite: GetModuleFileName failed");
        return;
    }

    WCHAR command_line[MAX_PATH + 128]{};
    swprintf_s(command_line, L"\"%s\" -tool-mod \"%s\"", current_process_path, WH_MOD_ID);

    HMODULE kernel_module = GetModuleHandleW(L"kernelbase.dll");
    if (!kernel_module)
        kernel_module = GetModuleHandleW(L"kernel32.dll");
    if (!kernel_module)
    {
        Wh_Log(L"Native Desktop Lite: kernel module not found");
        return;
    }

    using CreateProcessInternalW_t = BOOL(WINAPI*)(
        HANDLE, LPCWSTR, LPWSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES,
        WINBOOL, DWORD, LPVOID, LPCWSTR, LPSTARTUPINFOW,
        LPPROCESS_INFORMATION, PHANDLE);

    auto create_process_internal = reinterpret_cast<CreateProcessInternalW_t>(
        GetProcAddress(kernel_module, "CreateProcessInternalW"));
    if (!create_process_internal)
    {
        Wh_Log(L"Native Desktop Lite: CreateProcessInternalW not found");
        return;
    }

    STARTUPINFOW startup_info{};
    startup_info.cb = sizeof(startup_info);
    startup_info.dwFlags = STARTF_FORCEOFFFEEDBACK;

    PROCESS_INFORMATION process_info{};
    if (!create_process_internal(nullptr, current_process_path, command_line,
        nullptr, nullptr, FALSE, NORMAL_PRIORITY_CLASS, nullptr, nullptr,
        &startup_info, &process_info, nullptr))
    {
        Wh_Log(L"Native Desktop Lite: failed to launch tool process (error %lu)", GetLastError());
        return;
    }

    CloseHandle(process_info.hProcess);
    CloseHandle(process_info.hThread);
}

void Wh_ModSettingsChanged()
{
    if (g_isToolModProcessLauncher)
        return;
    WhTool_ModSettingsChanged();
}

void Wh_ModUninit()
{
    if (g_isToolModProcessLauncher)
        return;
    WhTool_ModUninit();
    ExitProcess(0);
}
