// WinLinkFixes.cpp
// Arregla símbolos de enlace en Windows: InitModule/DeinitModule (VST3) y GetScaleForHWND (HiDPI).

#ifdef _WIN32
  #include <windows.h>
#endif

// -------------------- 1) Stubs VST3 --------------------
bool InitModule()    { return true; }
bool DeinitModule()  { return true; }

// -------------------- 2) Helper HiDPI --------------------
#ifdef _WIN32

static float GetDpiScaleFromMonitor(HWND hwnd)
{
  if (!hwnd) return 1.f;

  HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  if (!hMon) return 1.f;

  // Intento 1: Shcore.dll -> GetDpiForMonitor
  HMODULE hShcore = LoadLibraryA("Shcore.dll");
  if (hShcore)
  {
    using GetDpiForMonitor_t = HRESULT (WINAPI*)(HMONITOR, int, UINT*, UINT*);
    if (auto f = reinterpret_cast<GetDpiForMonitor_t>(GetProcAddress(hShcore, "GetDpiForMonitor")))
    {
      UINT dx = 96, dy = 96; // 96 DPI => escala 1.0
      if (SUCCEEDED(f(hMon, /*MDT_EFFECTIVE_DPI*/ 0, &dx, &dy)))
      {
        FreeLibrary(hShcore);
        return static_cast<float>(dx) / 96.f;
      }
    }
    FreeLibrary(hShcore);
  }

  // Intento 2: User32.dll -> GetDpiForWindow (Win10+)
  if (HMODULE hUser = GetModuleHandleA("user32.dll"))
  {
    using GetDpiForWindow_t = UINT (WINAPI*)(HWND);
    if (auto gdfw = reinterpret_cast<GetDpiForWindow_t>(GetProcAddress(hUser, "GetDpiForWindow")))
      return static_cast<float>(gdfw(hwnd)) / 96.f;
  }

  return 1.f;
}

// Firma exacta que espera IGraphicsWin.obj
float GetScaleForHWND(HWND* pHWND)
{
  return (pHWND) ? GetDpiScaleFromMonitor(*pHWND) : 1.f;
}
#endif // _WIN32
