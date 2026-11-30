#pragma once

extern "C"
{
  void Window_StyleHookStub();

  int Window_IsNoBorder();
}

namespace Components
{
  class Window : public Component
  {
  public:
    typedef LRESULT(WndProcCallback)(WPARAM wParam, LPARAM lParam);
    typedef void(CreateCallback)();
    typedef void(DeviceChangeCallback)(WPARAM wParam, LPARAM lParam);

    Window();

    static int Width();
    static int Height();
    static int Width(HWND window);
    static int Height(HWND window);
    static void Dimension(RECT* rect);
    static void Dimension(HWND window, RECT* rect);

    static bool IsCursorWithin(HWND window);

    static HWND GetWindow();

    static void OnWndMessage(UINT Msg, Utils::Slot<WndProcCallback> callback);
    static void OnDeviceChange(Utils::Slot<DeviceChangeCallback> callback);

    static void OnCreate(Utils::Slot<CreateCallback> callback);

    static void ApplyDisplayMode();
    static void SyncDisplayMode();
  private:
    friend int (::Window_IsNoBorder)();

    static BOOL CursorVisible;
    static Dvar::Var NoBorder;
    static Dvar::Var NativeCursor;
    static std::unordered_map<UINT, Utils::Slot<WndProcCallback>> WndMessageCallbacks;
    static Utils::Signal<CreateCallback> CreateSignals;
    static Utils::Signal<DeviceChangeCallback> DeviceChangeSignals;

    static HWND MainWindow;

    static void ApplyCursor();

    static int IsNoBorder();

    static LRESULT WINAPI MessageHandler(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);

    static int WINAPI ShowCursorHook(BOOL show);
    static void DrawCursorStub(Game::ScreenPlacement* scrPlace, float x, float y, float w, float h, int horzAlign, int vertAlign, const float* color, Game::Material* material);

    static HWND WINAPI CreateMainWindow(DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle, int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam);

    static void EnableDpiAwareness();
  };
}
