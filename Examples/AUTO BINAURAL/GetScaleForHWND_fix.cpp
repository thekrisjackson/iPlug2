// GetScaleForHWND_fix.cpp
// Corrige el símbolo faltante con la **firma exacta** que espera IGraphicsWin.obj:
//   float GetScaleForHWND(HWND)
// Nota: En Windows, HWND ya es un puntero a HWND__, por eso **NO** debe ser HWND* aquí.

#include <windows.h>

static float ClampScale(float s)
{
  if (s < 0.5f) s = 0.5f;
  if (s > 8.0f) s = 8.0f;
  return s;
}

static float ScaleFromDPI(UINT dpi)
{
  return ClampScale(dpi ? (dpi / 96.0f) : 1.0f);
}

typedef UINT   (WINAPI *PFN_GetDpiForWindow)(HWND hwnd);
typedef HRESULT(WINAPI *PFN_GetDpiForMonitor)(HMONITOR, int /*MDT_EFFECTIVE_DPI*/, UINT*, UINT*);

extern "C" float GetScaleForHWND(HWND hwnd)
{
  // 1) Windows 10+: GetDpiForWindow
  if (HMODULE hUser32 = ::GetModuleHandleW(L"user32.dll"))
  {
    if (auto pGetDpiForWindow = reinterpret_cast<PFN_GetDpiForWindow>(
          ::GetProcAddress(hUser32, "GetDpiForWindow")))
    {
      if (hwnd)
      {
        if (UINT dpi = pGetDpiForWindow(hwnd))
          return ScaleFromDPI(dpi);
      }
    }
  }

  // 2) Windows 8.1+: GetDpiForMonitor (Shcore.dll)
  if (HMODULE hShcore = ::LoadLibraryW(L"Shcore.dll"))
  {
    if (auto pGetDpiForMonitor = reinterpret_cast<PFN_GetDpiForMonitor>(
          ::GetProcAddress(hShcore, "GetDpiForMonitor")))
    {
      if (hwnd)
      {
        HMONITOR hMon = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        UINT dpiX = 0, dpiY = 0;
        if (hMon && SUCCEEDED(pGetDpiForMonitor(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &dpiX, &dpiY)))
        {
          ::FreeLibrary(hShcore);
          return ScaleFromDPI(dpiX ? dpiX : dpiY);
        }
      }
    }
    ::FreeLibrary(hShcore);
  }

  // 3) Fallback clásico
  HDC hdc = hwnd ? ::GetDC(hwnd) : ::GetDC(NULL);
  if (hdc)
  {
    int dpi = ::GetDeviceCaps(hdc, LOGPIXELSX);
    if (hwnd) ::ReleaseDC(hwnd, hdc); else ::ReleaseDC(NULL, hdc);
    if (dpi > 0) return ScaleFromDPI((UINT)dpi);
  }

  return 1.0f; // último recurso
}
