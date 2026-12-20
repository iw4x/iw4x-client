#include "Window.hpp"
#include "FastFiles.hpp"

namespace Components
{
  Dvar::Var Window::NoBorder;
  Dvar::Var Window::NativeCursor;

  HWND Window::MainWindow = nullptr;
  BOOL Window::CursorVisible = TRUE;
  std::unordered_map<UINT, Utils::Slot<Window::WndProcCallback>> Window::WndMessageCallbacks;
  Utils::Signal<Window::CreateCallback> Window::CreateSignals;
  Utils::Signal<Window::DeviceChangeCallback> Window::DeviceChangeSignals;

  int Window::Width()
  {
    return Window::Width(Window::MainWindow);
  }

  int Window::Height()
  {
    return Window::Height(Window::MainWindow);
  }

  int Window::Width(HWND window)
  {
    RECT rect;
    Window::Dimension(window, &rect);
    return (rect.right - rect.left);
  }

  int Window::Height(HWND window)
  {
    RECT rect;
    Window::Dimension(window, &rect);
    return (rect.bottom - rect.top);
  }

  void Window::Dimension(RECT* rect)
  {
    Window::Dimension(Window::MainWindow, rect);
  }

  void Window::Dimension(HWND window, RECT* rect)
  {
    if (rect)
    {
      ZeroMemory(rect, sizeof(RECT));

      if (window && IsWindow(window))
      {
        GetWindowRect(window, rect);
      }
    }
  }

  bool Window::IsCursorWithin(HWND window)
  {
    RECT rect;
    POINT point;
    Window::Dimension(window, &rect);

    GetCursorPos(&point);

    return ((point.x - rect.left) > 0 && (point.y - rect.top) > 0 && (rect.right - point.x) > 0 && (rect.bottom - point.y) > 0);
  }

  HWND Window::GetWindow()
  {
    return Window::MainWindow;
  }

  void Window::OnWndMessage(UINT Msg, Utils::Slot<Window::WndProcCallback> callback)
  {
    WndMessageCallbacks.emplace(Msg, callback);
  }

  void Window::OnDeviceChange(Utils::Slot<Window::DeviceChangeCallback> callback)
  {
    DeviceChangeSignals.connect(callback);
  }

  void Window::OnCreate(Utils::Slot<CreateCallback> callback)
  {
    CreateSignals.connect(callback);
  }

  // Translate what the menus have changed to r_displayMode. This is called
  // right before R_RegisterDvars(), which makes the latched values current.
  //
  // On x86 the display mode is r_fullscreen plus our r_noborder, and that is
  // what our video menu still sets. x64 has the r_displayMode enum instead,
  // where 0 is fullscreen, 1 is windowed without border, and 2 is windowed.
  // The stock menu sets this one, so we have to support both.
  //
  void Window::ApplyDisplayMode()
  {
    const auto* mode = Game::Dvar_FindVar("r_displayMode");
    const auto* fullscreen = Game::Dvar_FindVar("r_fullscreen");

    // Before the first registration these are at most external dvars that
    // the config created. In this case there is nothing to translate and
    // SyncDisplayMode() will make r_fullscreen match r_displayMode.
    //
    if (!mode || mode->type != Game::DVAR_TYPE_ENUM || !fullscreen || fullscreen->type != Game::DVAR_TYPE_BOOL)
    {
      return;
    }

    const auto current = mode->current.integer;
    const auto latched = mode->latched.integer;

    // Note that our menu also sets r_displayMode, but to its current value
    // (see options_graphics_set.cfg). So if the latched value is different,
    // then r_displayMode is what has been changed.
    //
    // The menu sets r_fullscreen from the outside, which with the latch flag
    // only changes the latched value. Alt+Enter on the other hand sets
    // r_displayMode right away, current and latched alike, and leaves
    // r_fullscreen as it was. So compare r_fullscreen with itself and not
    // with r_displayMode, or we would undo every Alt+Enter here.
    //
    if (latched != current)
    {
      if (latched != 0)
      {
        Window::NoBorder.set(latched == 1);
      }
    }
    else if (fullscreen->latched.enabled != fullscreen->current.enabled)
    {
      Game::Dvar_SetInt(mode, fullscreen->latched.enabled ? 0 : 2);
    }
    else if (current == 1 && !Window::NoBorder.get<bool>())
    {
      Game::Dvar_SetInt(mode, 2);
    }
  }

  // Make r_fullscreen and r_noborder match r_displayMode. This is called
  // right after R_RegisterDvars(), and so before the window is created.
  //
  void Window::SyncDisplayMode()
  {
    const auto* mode = Game::Dvar_FindVar("r_displayMode");

    if (!mode || mode->type != Game::DVAR_TYPE_ENUM)
    {
      return;
    }

    const auto current = mode->current.integer;

    // x64 no longer registers r_fullscreen, so we do it with the x86 flags.
    //
    const auto* fullscreen = Game::Dvar_RegisterBool("r_fullscreen", current == 0, Game::DVAR_ARCHIVE | Game::DVAR_LATCH, "Display game full screen");
    Game::Dvar_SetBool(fullscreen, current == 0);

    // The menus keep copies of these, which options_graphics.cfg fills in
    // only when the video menu opens. But the apply popup of any options
    // menu writes them back (see options_graphics_set.cfg), so after an
    // Alt+Enter, applying an audio change would bring back the old mode.
    // The restart has closed the menus, so nothing the user changed is
    // pending in the copies, and we refresh the ones that exist the way
    // options_graphics.cfg would.
    //
    const std::pair<const char*, const Game::dvar_t*> copies[] = {{"ui_r_fullscreen", fullscreen}, {"ui_r_displayMode", mode}};

    for (const auto& [copy, dvar] : copies)
    {
      if (Game::Dvar_FindVar(copy))
      {
        Game::Dvar_SetFromStringByName(copy, Game::Dvar_DisplayableValue(dvar));
      }
    }

    // Note that we leave r_noborder alone if the mode is windowed since our
    // menu uses it to remove the border there.
    //
    if (current == 1)
    {
      Window::NoBorder.set(true);
    }
  }

  int Window::IsNoBorder()
  {
    return Window::NoBorder.get<bool>();
  }

  void Window::DrawCursorStub(Game::ScreenPlacement* scrPlace, float x, float y, float w, float h, int horzAlign, int vertAlign, const float* color, Game::Material* material)
  {
    if (Window::NativeCursor.get<bool>())
    {
      Window::CursorVisible = TRUE;
    }
    else
    {
      Game::UI_DrawHandlePic(scrPlace, x, y, w, h, horzAlign, vertAlign, color, material);
    }
  }

  int WINAPI Window::ShowCursorHook(BOOL show)
  {
    if (Window::NativeCursor.get<bool>() && IsWindow(Window::MainWindow) && GetForegroundWindow() == Window::MainWindow && Window::IsCursorWithin(Window::MainWindow))
    {
      static int count = 0;
      (show ? ++count : --count);

      if (count >= 0)
      {
        Window::CursorVisible = TRUE;
      }

      return count;
    }

    return ShowCursor(show);
  }

  HWND WINAPI Window::CreateMainWindow(DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle, int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam)
  {
    Window::MainWindow = CreateWindowExA(dwExStyle, lpClassName, lpWindowName, dwStyle, X, Y, nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam);

    CreateSignals();

    return Window::MainWindow;
  }

  void Window::ApplyCursor()
  {
    bool isLoading = !FastFiles::Ready();
    SetCursor(LoadCursor(nullptr, isLoading ? IDC_APPSTARTING : IDC_ARROW));
  }

  LRESULT WINAPI Window::MessageHandler(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
  {
    // Handle raw input device change events.
    //
    // Note that we delegate handling to DeviceChangeSignals(), which interprets
    // the event and performs any necessary updates to the gamepad state.
    //
    if (Msg == WM_INPUT_DEVICE_CHANGE)
    {
      DeviceChangeSignals(wParam, lParam);
    }

    if (const auto cb = WndMessageCallbacks.find(Msg); cb != WndMessageCallbacks.end())
    {
      return cb->second(lParam, wParam);
    }

    return Utils::Hook::Call<LRESULT(HWND, UINT, WPARAM, LPARAM)>(0x1402A90A0)(hWnd, Msg, wParam, lParam); // MainWndProc
  }

  void Window::EnableDpiAwareness()
  {
    const Utils::Library user32{"user32.dll"};

    user32.invokePascal<void>("SetProcessDpiAwarenessContext", DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  }

  Window::Window()
  {
    // Borderless window
    Window::NoBorder = Dvar::Register<bool>("r_noborder", true, Game::DVAR_ARCHIVE, "Do not use a border in windowed mode");
    Window::NativeCursor = Dvar::Register<bool>("ui_nativeCursor", false, Game::DVAR_ARCHIVE, "Display native cursor");

    // Note that x64 picks the window style by r_displayMode, and we only
    // replace the windowed one, which is the only one r_noborder is about.
    //
    Utils::Hook(0x1400327B4, Window_StyleHookStub, HOOK_CALL).install()->quick(); // Vid_CreateWindow

    // Main window creation
    Utils::Hook::Nop(0x140032853, 1);
    Utils::Hook(0x140032854, Window::CreateMainWindow, HOOK_CALL).install()->quick();

    // Mark the cursor as visible
    Utils::Hook(0x14026F3BA, Window::DrawCursorStub, HOOK_CALL).install()->quick();

    // Draw the cursor if necessary
    Scheduler::Loop([]
    {
      if (Window::NativeCursor.get<bool>() && IsWindow(Window::MainWindow) && GetForegroundWindow() == Window::MainWindow && Window::IsCursorWithin(Window::MainWindow))
      {
        int value = 0;
        Window::ApplyCursor();

        if (Window::CursorVisible)
        {
          while ((value = ShowCursor(TRUE)) < 0) {};
          while (value > 0) { value = ShowCursor(FALSE); } // Set display counter to 0
        }
        else
        {
          while ((value = ShowCursor(FALSE)) >= 0) {};
          while (value < -1) { value = ShowCursor(TRUE); } // Set display counter to -1
        }

        Window::CursorVisible = FALSE;
      }
    }, Scheduler::Pipeline::RENDERER);

    // Don't let the game interact with the native cursor
    Utils::Hook::Set(0x1403616E0, Window::ShowCursorHook);

    // Use custom message handler
    //
    // On x86 we set the window procedure that the game puts in its window
    // class. On x64 the game loads its address with a lea, whose 32-bit
    // displacement can't reach our module, so we point it at a relay.
    //
    Utils::Hook::Displace(0x1402A4383, 7, 0x1402A90A0, reinterpret_cast<uintptr_t>(Utils::Hook::Relay(0x1402A4383 + 7, reinterpret_cast<void*>(Window::MessageHandler))));

    Window::OnWndMessage(WM_SETCURSOR, [](WPARAM, LPARAM)
    {
      Window::ApplyCursor();
      return TRUE;
    });

    // Register for raw input device notifications when the window is created.
    //
    // This allows the system to notify us when a gamepad is connected or
    // disconnected, without requiring explicit polling. We request
    // notifications specifically for gamepad-class HID devices.
    //
    Window::OnCreate([]()
    {
      RAWINPUTDEVICE rid{};
      rid.usUsagePage = HID_USAGE_PAGE_GENERIC;
      rid.usUsage = HID_USAGE_GENERIC_GAMEPAD;
      rid.dwFlags = RIDEV_DEVNOTIFY;
      rid.hwndTarget = Window::MainWindow;

      if (!RegisterRawInputDevices(&rid, 1, sizeof(rid)))
      {
        // Some systems may reject usage-specific registration. In that case,
        // fall back to receiving notifications for all devices within the
        // generic desktop page. We lose precision but still receive updates.
        //
        rid.usUsage = 0x00;
        RegisterRawInputDevices(&rid, 1, sizeof(rid));
      }
    });

    Window::EnableDpiAwareness();
  }
}

int Window_IsNoBorder()
{
  return Components::Window::IsNoBorder();
}
