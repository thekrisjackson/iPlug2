# Sistema de Licencias Completo - FOCUS
## Código completo para aplicar a otros plugins

---

## 1. INCLUDES NECESARIOS (en el .cpp)

```cpp
#ifdef OS_WIN
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "shell32.lib")
#else
#include <cstdlib>
#endif
```

---

## 2. HELPERS DE URL Y HTTP

```cpp
/*=============================  Open URL helper  =============================*/
namespace
{
#ifdef OS_WIN
static void FO_OpenUrlInBrowser(const std::string& url)
{
  if (url.empty())
    return;

  int wlen = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
  if (wlen <= 0)
    return;

  std::wstring wurl;
  wurl.resize((size_t) wlen);
  MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, &wurl[0], wlen);

  ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
#else
static void FO_OpenUrlInBrowser(const std::string& url)
{
  if (url.empty())
    return;
  std::string cmd = "open \"";
  cmd += url;
  cmd += "\"";
  std::system(cmd.c_str());
}
#endif
} // namespace
```

---

## 3. HTTP POST CON WINHTTP (Windows)

```cpp
/*=============================  License HTTP helpers  =============================*/
namespace
{
#ifdef OS_WIN
struct WinHttpScopedHandle
{
  HINTERNET handle = nullptr;
  explicit WinHttpScopedHandle(HINTERNET h = nullptr) : handle(h) {}
  ~WinHttpScopedHandle()
  {
    if (handle)
      WinHttpCloseHandle(handle);
  }
  WinHttpScopedHandle(const WinHttpScopedHandle&) = delete;
  WinHttpScopedHandle& operator=(const WinHttpScopedHandle&) = delete;
};

static bool FO_HttpPostJson_WinHttp(const wchar_t* host,
                                    const wchar_t* path,
                                    const std::string& jsonBody,
                                    std::string& outResponse,
                                    DWORD& outStatusCode)
{
  outResponse.clear();
  outStatusCode = 0;

  WinHttpScopedHandle session(WinHttpOpen(L"FutureOne Focus/1.0",
                                          WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                          WINHTTP_NO_PROXY_NAME,
                                          WINHTTP_NO_PROXY_BYPASS,
                                          0));
  if (!session.handle)
    return false;

  WinHttpSetTimeouts(session.handle, 3000, 3000, 10000, 10000);

  WinHttpScopedHandle connect(WinHttpConnect(session.handle,
                                             host,
                                             INTERNET_DEFAULT_HTTPS_PORT,
                                             0));
  if (!connect.handle)
    return false;

  WinHttpScopedHandle request(WinHttpOpenRequest(connect.handle,
                                                 L"POST",
                                                 path,
                                                 nullptr,
                                                 WINHTTP_NO_REFERER,
                                                 WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                 WINHTTP_FLAG_SECURE));
  if (!request.handle)
    return false;

  const DWORD bodySize = static_cast<DWORD>(jsonBody.size());
  BOOL ok = WinHttpSendRequest(request.handle,
                               L"Content-Type: application/json\r\n",
                               0,
                               (LPVOID) jsonBody.data(),
                               bodySize,
                               bodySize,
                               0);
  if (!ok)
    return false;

  ok = WinHttpReceiveResponse(request.handle, nullptr);
  if (!ok)
    return false;

  DWORD statusCode = 0;
  DWORD statusSize = sizeof(statusCode);
  if (WinHttpQueryHeaders(request.handle,
                          WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX,
                          &statusCode,
                          &statusSize,
                          WINHTTP_NO_HEADER_INDEX))
  {
    outStatusCode = statusCode;
  }

  for (;;)
  {
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request.handle, &available))
      return false;

    if (available == 0)
      break;

    std::string chunk;
    chunk.resize(available);

    DWORD bytesRead = 0;
    if (!WinHttpReadData(request.handle, chunk.data(), available, &bytesRead))
      return false;

    chunk.resize(bytesRead);
    outResponse.append(chunk);
  }

  return true;
}
#endif // OS_WIN
} // namespace
```

---

## 4. PARSING JSON (lightweight)

```cpp
static inline std::string FO_Trim(const std::string& text)
{
  const auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
  size_t start = 0;
  size_t end = text.size();
  while (start < end && isSpace(text[start]))
    ++start;
  while (end > start && isSpace(text[end - 1]))
    --end;
  return text.substr(start, end - start);
}

static bool FO_FindJsonToken(const std::string& json,
                             const char* key,
                             std::string& outToken,
                             bool& isStringValue)
{
  const std::string needle = std::string("\"") + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos)
    return false;

  pos = json.find(':', pos);
  if (pos == std::string::npos)
    return false;

  ++pos;
  while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])))
    ++pos;

  if (pos >= json.size())
    return false;

  if (json[pos] == '"')
  {
    isStringValue = true;
    std::string value;
    ++pos;
    bool escape = false;
    for (; pos < json.size(); ++pos)
    {
      const char ch = json[pos];
      if (escape)
      {
        value.push_back(ch);
        escape = false;
        continue;
      }

      if (ch == '\\')
      {
        escape = true;
        continue;
      }

      if (ch == '"')
      {
        outToken = value;
        return true;
      }

      value.push_back(ch);
    }
    return false;
  }

  isStringValue = false;
  size_t end = pos;
  while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != ']')
    ++end;

  outToken = FO_Trim(json.substr(pos, end - pos));
  return true;
}

static bool FO_ParseJsonString(const std::string& json, const char* key, std::string& outValue)
{
  std::string token;
  bool isString = false;
  if (!FO_FindJsonToken(json, key, token, isString))
    return false;

  if (!isString)
  {
    outValue = token;
    return true;
  }

  outValue = token;
  return true;
}

static bool FO_ParseJsonBool(const std::string& json, const char* key, bool& outValue)
{
  std::string token;
  bool isString = false;
  if (!FO_FindJsonToken(json, key, token, isString))
    return false;

  std::string lowered = token;
  std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

  if (lowered == "true" || lowered == "1")
  {
    outValue = true;
    return true;
  }
  if (lowered == "false" || lowered == "0")
  {
    outValue = false;
    return true;
  }

  if (isString)
  {
    if (lowered == "yes")
    {
      outValue = true;
      return true;
    }
    if (lowered == "no")
    {
      outValue = false;
      return true;
    }
  }

  return false;
}
```

---

## 5. ESTRUCTURA DE RESPUESTA Y FUNCIÓN DE CHECK

```cpp
struct FocusLicenseResponse
{
  bool requestSucceeded = false;
  bool ok = false;
  std::string status;
  std::string serial;
  std::string email;
  std::string product = "FOCUS";  // ⚠️ CAMBIAR POR EL NOMBRE DEL PLUGIN
  DWORD httpStatus = 0;
  std::string rawResponse;
  std::string error;

  bool loginRequired = false;
  std::string loginUrl;
};

static FocusLicenseResponse FOCUS_CheckLicense(const std::string& serial, const std::string& email)
{
  FocusLicenseResponse result;
  result.serial = serial;
  result.email = email;

#ifdef OS_WIN
  static const wchar_t* kHost = L"futureoneaudio-ryei8sbc2r.live-website.com";
  static const wchar_t* kPath = L"/wp-json/futureone/v1/check-license";

  std::ostringstream bodyStream;
  bodyStream << "{\"product\":\"" << result.product << "\"," 
             << "\"serial\":\"" << serial << "\"";
  if (!email.empty())
  {
    bodyStream << ",\"email\":\"" << email << "\"";
  }
  bodyStream << "}";

  std::string response;
  DWORD statusCode = 0;
  if (!FO_HttpPostJson_WinHttp(kHost, kPath, bodyStream.str(), response, statusCode))
  {
    result.error = "WinHTTP request failed";
    result.httpStatus = statusCode;
    return result;
  }

  result.requestSucceeded = true;
  result.httpStatus = statusCode;
  result.rawResponse = response;

  bool okValue = false;
  if (FO_ParseJsonBool(response, "ok", okValue))
    result.ok = okValue;

  std::string parsedStatus;
  if (FO_ParseJsonString(response, "status", parsedStatus))
    result.status = parsedStatus;

  std::string parsedSerial;
  if (FO_ParseJsonString(response, "serial", parsedSerial) && !parsedSerial.empty())
    result.serial = parsedSerial;

  std::string parsedEmail;
  if (FO_ParseJsonString(response, "email", parsedEmail) && !parsedEmail.empty())
    result.email = parsedEmail;

  std::string parsedProduct;
  if (FO_ParseJsonString(response, "product", parsedProduct) && !parsedProduct.empty())
    result.product = parsedProduct;

  bool lr = false;
  if (FO_ParseJsonBool(response, "loginRequired", lr) ||
      FO_ParseJsonBool(response, "login_required", lr))
  {
    result.loginRequired = lr;
  }

  std::string loginUrl;
  if (FO_ParseJsonString(response, "loginUrl", loginUrl) ||
      FO_ParseJsonString(response, "login_url", loginUrl))
  {
    result.loginUrl = loginUrl;
  }

  if (!result.ok && result.error.empty())
  {
    result.error = "License API responded with ok:false";
  }
#else
  (void) serial;
  (void) email;
  result.error = "Online activation is only available on Windows builds right now";
#endif

  return result;
}

static void FO_DebugLog(const std::string& text)
{
  std::string line = "[FOCUS] " + text + "\n";  // ⚠️ CAMBIAR [FOCUS] POR EL NOMBRE DEL PLUGIN
#ifdef OS_WIN
  OutputDebugStringA(line.c_str());
#endif
  std::fputs(line.c_str(), stdout);
}
```

---

## 6. CLASE LicenseDialogOverlay

```cpp
/*=============================  License Dialog Overlay (non-interactive)  =============================*/
class LicenseDialogOverlay final : public IControl
{
public:
  LicenseDialogOverlay(const IRECT& bounds) : IControl(bounds)
  {
    SetIgnoreMouse(true);
  }
  
  bool IsHit(float, float) const override { return false; }
  
  void Draw(IGraphics& g) override
  {
    if (mVisible)
    {
      g.FillRect(IColor(180, 0, 0, 0), mRECT);
    }
  }
  
  void SetVisible(bool visible) { mVisible = visible; SetDirty(true); }
  
private:
  bool mVisible = false;
};
```

---

## 7. CLASE LicenseDialogControl (COMPLETA)

```cpp
/*=============================  License Dialog Control  =============================*/
class LicenseDialogControl final : public IControl
{
public:
  LicenseDialogControl(const IRECT& bounds, int tag)
  : IControl(bounds, kNoParameter)
  {
    mEmailInput.clear();
    mSerialInput.clear();
    mMessage[0] = '\0';
    mVisible = false;
    mActivateClicked = false;
    SetIgnoreMouse(false);
  }
  
  bool IsHit(float x, float y) const override
  {
    return mVisible && mRECT.Contains(x, y);
  }

  void Draw(IGraphics& g) override
  {
    if (!mVisible)
      return;
    
    const float R = 12.f;
    const IColor bgCol(240, 20, 22, 26);
    const IColor borderCol(200, 100, 105, 110);
    
    g.FillRoundRect(bgCol, mRECT, R);
    g.PathRoundRect(mRECT, R);
    g.PathStroke(borderCol, 2.f, IStrokeOptions(), nullptr);
    
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    
    g.DrawText(IText(24, IColor(255, 245, 194, 26), "Roboto-Regular",
                     EAlign::Center, EVAlign::Top),
               "License Activation",
               IRECT(content.L, content.T, content.R, content.T + 40.f));
    
    float y = content.T + 50.f;
    
    if (mMessage[0] != '\0')
    {
      IColor msgCol = (mIsValid
                       ? IColor(255, 100, 200, 100)
                       : IColor(255, 240, 100, 100));
      g.DrawText(IText(14, msgCol, "Roboto-Regular", EAlign::Center, EVAlign::Top),
                 mMessage, IRECT(content.L, y, content.R, y + 30.f));
      y += 35.f;
    }
    
    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        double timeLeft = lm.GetDemoTimeRemaining();
        if (timeLeft > 0.0)
        {
          char demoMsg[128];
          bool isMuted = lm.IsMuted();
          if (isMuted)
            std::snprintf(demoMsg, sizeof(demoMsg),
                          "DEMO MODE - Muted for %.1f seconds", timeLeft);
          else
            std::snprintf(demoMsg, sizeof(demoMsg),
                          "DEMO MODE - %.1f seconds remaining", timeLeft);
          
          g.DrawText(IText(12, IColor(200, 240, 200, 100), "Roboto-Regular",
                           EAlign::Center, EVAlign::Top),
                     demoMsg, IRECT(content.L, y, content.R, y + 25.f));
          y += 30.f;
        }
      }
    }
    
    g.DrawText(IText(14, IColor(220, 220, 220, 220), "Roboto-Regular",
                     EAlign::Near, EVAlign::Top),
               "Enter Account Email:",
               IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;
    
    IRECT emailRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(IColor(255, 30, 30, 30), emailRect, 8.f);
    g.PathRoundRect(emailRect, 8.f);
    g.PathStroke(IColor(255, 80, 80, 80), 1.0f, IStrokeOptions(), nullptr);
    
    std::string emailDisplay = mEmailInput.empty()
                                 ? std::string("your@email.com")
                                 : mEmailInput;
    g.DrawText(IText(14, IColor(255, 220, 220, 220), "Roboto-Regular",
                     EAlign::Near, EVAlign::Middle),
               emailDisplay.c_str(),
               emailRect.GetPadded(-8.f, -8.f, -8.f, -8.f));
    
    y += 50.f;
    
    g.DrawText(IText(14, IColor(220, 220, 220, 220), "Roboto-Regular",
                     EAlign::Near, EVAlign::Top),
               "Enter Serial Number:",
               IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;
    
    IRECT inputRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(IColor(255, 40, 42, 46), inputRect, 6.f);
    g.PathRoundRect(inputRect, 6.f);
    g.PathStroke(IColor(180, 120, 125, 130), 1.5f, IStrokeOptions(), nullptr);
    
    std::string displayText = mSerialInput;
    if (displayText.empty())
      displayText = "FOCUS-2025-XXXX-XXXX-XXXX";  // ⚠️ CAMBIAR POR EL FORMATO DEL PLUGIN
    
    IColor textCol = (displayText == "FOCUS-2025-XXXX-XXXX-XXXX"
                      ? IColor(150, 150, 150, 150)
                      : IColor(255, 255, 255, 255));
    g.DrawText(IText(13, textCol, "Roboto-Regular",
                     EAlign::Near, EVAlign::Middle),
               displayText.c_str(),
               inputRect.GetPadded(-8.f, -8.f, -8.f, -8.f));
    
    y += 50.f;
    
    const float btnH = 36.f;

    IRECT activateRect(content.L, y, content.R, y + btnH);
    DrawButton(g, activateRect, "Activate", mActivateHover);
    y += btnH + 20.f;
    
    IRECT closeRect(content.L + content.W() * 0.25f, y,
                    content.R - content.W() * 0.25f, y + 32.f);
    DrawButton(g, closeRect, "Close", mCloseHover);
  }
  
  void DrawButton(IGraphics& g, const IRECT& r, const char* label, bool hover)
  {
    const float R = 6.f;
    IColor bgCol = hover
                   ? IColor(255, 60, 64, 70)
                   : IColor(255, 50, 52, 56);
    IColor borderCol = hover
                       ? IColor(255, 150, 155, 160)
                       : IColor(200, 100, 105, 110);
    
    g.FillRoundRect(bgCol, r, R);
    g.PathRoundRect(r, R);
    g.PathStroke(borderCol, 1.5f, IStrokeOptions(), nullptr);
    
    g.DrawText(IText(14, IColor(255, 255, 255, 255), "Roboto-Regular",
                     EAlign::Center, EVAlign::Middle),
               label, r);
  }
  
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mVisible)
      return;
    
    if (!mRECT.Contains(x, y))
    {
      HideDialog();
      return;
    }
    
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    
    float yPos = content.T + 50.f;
    
    if (mMessage[0] != '\0')
      yPos += 35.f;
    
    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        if (lm.GetDemoTimeRemaining() > 0.0)
          yPos += 30.f;
      }
    }
    
    yPos += 25.f;
    IRECT emailRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;
    
    yPos += 25.f;
    IRECT inputRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;
    
    const float btnH = 36.f;

    IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 20.f;

    IRECT closeRect(content.L + content.W() * 0.25f, yPos,
                    content.R - content.W() * 0.25f, yPos + 32.f);
    
    if (activateRect.Contains(x, y))
    {
      mActivateClicked = true;
      
      auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
      if (plug)
      {
        std::string email = mEmailInput;
        std::string serial = mSerialInput;

        auto trim = [](std::string& s)
        {
          while (!s.empty() && std::isspace((unsigned char) s.front()))
            s.erase(s.begin());
          while (!s.empty() && std::isspace((unsigned char) s.back()))
            s.pop_back();
        };
        trim(email);

        if (email.empty())
        {
          SetMessage("Enter your Future One account email", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        if (serial.empty())
        {
          SetMessage("Enter serial first", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        std::string cleaned;
        for (char c : serial)
        {
          unsigned char uc = (unsigned char) c;
          if ((uc >= 'A' && uc <= 'Z') ||
              (uc >= 'a' && uc <= 'z') ||
              (uc >= '0' && uc <= '9') ||
              c == '-')
          {
            cleaned.push_back(c);
          }
        }
        serial = cleaned;
        std::transform(serial.begin(), serial.end(), serial.begin(),
                       [](unsigned char c) { return (char) std::toupper(c); });

        if (serial.empty())
        {
          SetMessage("Invalid serial format", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        plug->OnLicenseEntered(email, serial);
      }
      
      SetDirty(true);
      mActivateClicked = false;
      return;
    }

    if (closeRect.Contains(x, y))
    {
      HideDialog();
      return;
    }

    if (emailRect.Contains(x, y))
    {
      if (GetUI())
        GetUI()->CreateTextEntry(*this, IText(13), emailRect,
                                 mEmailInput.c_str(), 0);
      SetDirty(true);
      return;
    }
    
    if (inputRect.Contains(x, y))
    {
      if (GetUI())
        GetUI()->CreateTextEntry(*this, IText(13), inputRect,
                                 mSerialInput.c_str(), 1);
      SetDirty(true);
      return;
    }
  }
  
  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    mActivateClicked = false;
    IControl::OnMouseUp(x, y, mod);
  }
  
  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    if (!mVisible)
      return;
    
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    
    float yPos = content.T + 50.f;
    
    if (mMessage[0] != '\0')
      yPos += 35.f;
    
    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        if (lm.GetDemoTimeRemaining() > 0.0)
          yPos += 30.f;
      }
    }
    
    yPos += 25.f;
    yPos += 50.f;
    yPos += 25.f;
    yPos += 50.f;
    
    const float btnH = 36.f;
    IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 20.f;
    IRECT closeRect(content.L + content.W() * 0.25f, yPos,
                    content.R - content.W() * 0.25f, yPos + 32.f);
    
    bool newActivateHover = activateRect.Contains(x, y);
    bool newCloseHover    = closeRect.Contains(x, y);
    
    if (newActivateHover != mActivateHover ||
        newCloseHover    != mCloseHover)
    {
      mActivateHover = newActivateHover;
      mCloseHover    = newCloseHover;
      SetDirty(true);
    }
  }

  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    if (mActivateClicked)
      return;
    
    if (!str)
      return;
    
    std::string input = str;
    input.erase(std::remove_if(input.begin(), input.end(),
                               [](unsigned char c) {
                                 return c < 32 && c != '\t';
                               }),
                input.end());
    
    if (valIdx == 0)
    {
      auto trim = [](std::string& s)
      {
        while (!s.empty() && std::isspace((unsigned char) s.front()))
          s.erase(s.begin());
        while (!s.empty() && std::isspace((unsigned char) s.back()))
          s.pop_back();
      };
      trim(input);
      mEmailInput = input;
    }
    else
    {
      input.erase(std::remove_if(input.begin(), input.end(),
                                 [](unsigned char c) {
                                   return std::isspace((unsigned char)c);
                                 }),
                  input.end());
      std::string cleaned;
      cleaned.reserve(input.size());
      for (char c : input)
      {
        unsigned char uc = (unsigned char) c;
        if ((uc >= 'A' && uc <= 'Z') ||
            (uc >= 'a' && uc <= 'z') ||
            (uc >= '0' && uc <= '9') ||
            c == '-')
        {
          cleaned.push_back(c);
        }
      }
      mSerialInput = cleaned;
    }
    
    ClearMessage();
    SetDirty(true);
  }
  
  void SetMessage(const char* msg, bool isValid)
  {
    if (msg)
    {
      std::strncpy(mMessage, msg, sizeof(mMessage) - 1);
      mMessage[sizeof(mMessage) - 1] = '\0';
    }
    else
    {
      mMessage[0] = '\0';
    }
    mIsValid = isValid;
    SetDirty(true);
  }
  
  void ClearMessage()
  {
    mMessage[0] = '\0';
    SetDirty(false);
  }
  
  void Show()
  {
    mVisible = true;
    SetDirty(true);
    
    if (GetUI())
    {
      if (auto* overlay = GetUI()->GetControlWithTag(kTagLicenseDialog + 1))
      {
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(true);
      }
      GetUI()->SetAllControlsDirty();
    }
  }
  
  void HideDialog()
  {
    mVisible = false;
    SetDirty(true);
    
    if (GetUI())
    {
      if (auto* overlay = GetUI()->GetControlWithTag(kTagLicenseDialog + 1))
      {
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(false);
      }
      
      if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
      {
        auto& lm = plug->GetLicenseManager();
        if (lm.GetStatus() != LicenseManager::LicenseStatus::Licensed)
        {
          mEmailInput.clear();
          mSerialInput.clear();
        }
      }
      
      GetUI()->SetAllControlsDirty();
    }
  }

private:
  std::string mEmailInput;
  std::string mSerialInput;
  char mMessage[256]{};
  bool mIsValid = false;
  bool mActivateHover = false;
  bool mCloseHover = false;
  bool mVisible = false;
  bool mActivateClicked = false;
};
```

---

## 8. CLASE LicenseButtonControl (botón en el header)

```cpp
class LicenseButtonControl final : public IControl
{
public:
  LicenseButtonControl(const IRECT& r) : IControl(r) 
  {
    SetIgnoreMouse(false);
  }
  void Draw(IGraphics& g) override
  {
    const float R = 6.f;
    IColor bgCol = mHover ? IColor(255, 60, 64, 70) : IColor(200, 50, 52, 56);
    IColor borderCol = IColor(200, 245, 194, 26);
    
    g.FillRoundRect(bgCol, mRECT, R);
    g.PathRoundRect(mRECT, R);
    g.PathStroke(borderCol, 1.5f, IStrokeOptions(), nullptr);
    
    auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
    const char* label = "License";
    if (plug)
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Licensed)
        label = "Licensed";
      else if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
        label = "Demo";
    }
    
    g.DrawText(IText(12, IColor(255, 245, 194, 26), "Roboto-Regular", 
                      EAlign::Center, EVAlign::Middle), label, mRECT);
  }
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (mRECT.Contains(x, y))
    {
      auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
      if (plug)
      {
        plug->ShowLicenseDialog();
        if (GetUI())
        {
          GetUI()->SetAllControlsDirty();
        }
      }
      SetDirty(true);
    }
  }
  void OnMouseOver(float, float, const IMouseMod&) override
  {
    mHover = true;
    SetDirty(false);
  }
  void OnMouseOut() override
  {
    mHover = false;
    SetDirty(false);
  }
private:
  bool mHover = false;
};
```

---

## 9. ENUM TAG (en el .h)

```cpp
enum ECtrlTags
{
  kTagPlot = 1000,
  kTagLicenseEntry = 2000,
  kTagLicensePaste = 2001,
  kTagLicenseStatus = 2002,
  kTagLicenseDialog = 2003
};
```

---

## 10. VARIABLES MIEMBRO EN EL HEADER (.h)

```cpp
class PLUG_CLASS_NAME final : public iplug::Plugin
{
public:
  // ... constructor y métodos ...

  // License management
  LicenseManager& GetLicenseManager() { return mLicenseManager; }
#if IPLUG_EDITOR
  void DoActivateLicense(const std::string& email, const std::string& serial, bool notifyUI);
  void OnLicenseEntered(const std::string& email, const std::string& serial);
  void ShowLicenseDialog();
#endif

private:
  LicenseManager mLicenseManager;
  bool        mLicenseOK = false;
  std::string mLicenseStatus;
  std::string mLicenseEmail;
  std::string mLicenseSerial;
};
```

---

## 11. MÉTODOS DEL PLUGIN (.cpp)

```cpp
#if IPLUG_EDITOR
void IPlugEffect::DoActivateLicense(const std::string& email, const std::string& serial, bool notifyUI)
{
  const FocusLicenseResponse response = FOCUS_CheckLicense(serial, email);

  mLicenseEmail  = response.email.empty()  ? email  : response.email;
  mLicenseSerial = response.serial.empty() ? serial : response.serial;
  mLicenseStatus = response.status.empty() ? std::string() : response.status;
  mLicenseOK     = response.ok;

  bool openedBrowser = false;

#ifdef OS_WIN
  if (!response.loginUrl.empty() && (response.loginRequired || !response.ok))
  {
    FO_DebugLog("Opening browser for login/activation...");
    FO_OpenUrlInBrowser(response.loginUrl);
    openedBrowser = true;
  }
#endif

  std::ostringstream logMsg;
  logMsg << "DoActivateLicense ok=" << (response.ok ? "true" : "false")
         << " status=" << (mLicenseStatus.empty() ? "n/a" : mLicenseStatus)
         << " http=" << response.httpStatus;
  if (!response.rawResponse.empty())
    logMsg << " raw=" << response.rawResponse;
  if (!response.error.empty())
    logMsg << " error=" << response.error;
  if (response.loginRequired)
    logMsg << " loginRequired=true";
  if (openedBrowser)
    logMsg << " openedBrowser=true";
  FO_DebugLog(logMsg.str());

  if (notifyUI && GetUI())
  {
    if (auto* dlg = dynamic_cast<LicenseDialogControl*>(GetUI()->GetControlWithTag(kTagLicenseDialog)))
    {
      if (response.ok)
      {
        dlg->SetMessage("License activated successfully!", true);
      }
      else if (response.loginRequired || openedBrowser)
      {
        dlg->SetMessage("Please log in on the website that just opened,\nthen click ACTIVATE again.", false);
      }
      else
      {
        const std::string msg = response.error.empty()
                                  ? "License server rejected the request"
                                  : response.error;
        dlg->SetMessage(msg.c_str(), false);
      }

      dlg->SetDirty(true);
      GetUI()->SetAllControlsDirty();
    }
  }
}

void IPlugEffect::OnLicenseEntered(const std::string& emailIn,
                                   const std::string& serialIn)
{
  std::string email = emailIn;
  while (!email.empty() && std::isspace((unsigned char) email.front()))
    email.erase(email.begin());
  while (!email.empty() && std::isspace((unsigned char) email.back()))
    email.pop_back();

  std::string serial = serialIn;
  serial.erase(std::remove_if(serial.begin(), serial.end(),
                              [](unsigned char c)
                              {
                                return std::isspace((unsigned char) c);
                              }),
               serial.end());
  std::transform(serial.begin(), serial.end(), serial.begin(),
                 [](unsigned char c) { return (char) std::toupper(c); });

  DoActivateLicense(email, serial, true);

  if (mLicenseOK)
  {
    const std::string storedEmail  = mLicenseEmail.empty()  ? email  : mLicenseEmail;
    const std::string storedSerial = mLicenseSerial.empty() ? serial : mLicenseSerial;

    mLicenseManager.SetActivationEmail(storedEmail);
    bool isValid = mLicenseManager.ValidateSerial(storedSerial);

    if (isValid && mLicenseManager.GetStatus() == LicenseManager::LicenseStatus::Licensed)
    {
      if (GetUI())
      {
        if (auto* dlgBase = GetUI()->GetControlWithTag(kTagLicenseDialog))
        {
          if (auto* dlg = dynamic_cast<LicenseDialogControl*>(dlgBase))
            dlg->HideDialog();
        }
        GetUI()->SetAllControlsDirty();
      }
    }
  }
}

void IPlugEffect::ShowLicenseDialog()
{
#if IPLUG_EDITOR
  if (!GetUI())
    return;
    
  IControl* dlg = GetUI()->GetControlWithTag(kTagLicenseDialog);
  if (!dlg)
    return;
  
  LicenseDialogControl* licenseDlg = dynamic_cast<LicenseDialogControl*>(dlg);
  if (licenseDlg)
  {
    licenseDlg->ClearMessage();
    licenseDlg->Show();
  }
  else
  {
    dlg->Hide(false);
    dlg->SetDirty(true);
    GetUI()->SetAllControlsDirty();
  }
#endif
}
#endif
```

---

## 12. INTEGRACIÓN EN EL CONSTRUCTOR (mLayoutFunc)

```cpp
// Dentro de mLayoutFunc, después de crear los controles principales:

// License status button (small button in header)
const float licenseBtnW = 110.f;
const float licenseBtnH = 28.f;
const float licenseBtnTop = headerTop + headerH + 4.f - 15.f;
IRECT licenseBtnRect(bg.R - 20.f - licenseBtnW,
                     licenseBtnTop,
                     bg.R - 20.f,
                     licenseBtnTop + licenseBtnH);
g->AttachControl(new LicenseButtonControl(licenseBtnRect));

// License dialog overlay (non-interactive background) - attach first so it's behind
auto* overlay = new LicenseDialogOverlay(bg);
overlay->SetVisible(false);
overlay->SetIgnoreMouse(true);
g->AttachControl(overlay, kTagLicenseDialog + 1);

// License dialog (initially hidden via mVisible flag) - attach LAST so it's on top
const float dialogW = 480.f;
const float dialogH = 350.f;
IRECT dialogRect(bg.MW() - dialogW * 0.5f, bg.MH() - dialogH * 0.5f,
                 bg.MW() + dialogW * 0.5f, bg.MH() + dialogH * 0.5f);
auto* licenseDialog = new LicenseDialogControl(dialogRect, kTagLicenseDialog);
licenseDialog->SetIgnoreMouse(false);
g->AttachControl(licenseDialog, kTagLicenseDialog);
```

---

## 13. ACTUALIZACIÓN EN ProcessBlock (DSP)

```cpp
#if IPLUG_DSP
void IPlugEffect::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  const float fs = (float) GetSampleRate();
  
  // Update license demo timer
  mLicenseManager.UpdateDemoTimer(fs, nFrames);
  
  // Check if muted (demo mode)
  const bool isMuted = mLicenseManager.IsMuted();

  // ... resto del procesamiento de audio ...
  
  // Si isMuted es true, silenciar la salida
  if (isMuted)
  {
    for (int s = 0; s < nFrames; ++s)
    {
      if (nOut>0) outputs[0][s] = 0.f;
      if (nOut>1) outputs[1][s] = 0.f;
    }
    return;
  }
  
  // ... resto del procesamiento normal ...
}
#endif
```

---

## ⚠️ CAMBIOS NECESARIOS AL APLICAR A OTRO PLUGIN

1. **Nombre del producto**: Cambiar `"FOCUS"` por el nombre del plugin en:
   - `FocusLicenseResponse::product = "FOCUS"`
   - `FO_DebugLog("[FOCUS] ...")`
   - Placeholder del serial: `"FOCUS-2025-XXXX-XXXX-XXXX"`

2. **Nombre de la clase**: Cambiar `IPlugEffect` por el nombre de tu clase de plugin en:
   - `dynamic_cast<IPlugEffect*>(GetDelegate())`
   - Todas las referencias a la clase del plugin

3. **Nombre de la función**: Cambiar `FOCUS_CheckLicense` por algo como `YOURPLUGIN_CheckLicense`

4. **Nombre de la estructura**: Cambiar `FocusLicenseResponse` por `YourPluginLicenseResponse` (o mantener genérico)

---

## ✅ CHECKLIST DE APLICACIÓN

- [ ] Copiar includes (sección 1)
- [ ] Copiar helpers de URL (sección 2)
- [ ] Copiar HTTP POST WinHTTP (sección 3)
- [ ] Copiar parsing JSON (sección 4)
- [ ] Copiar estructura y función de check (sección 5) - **CAMBIAR NOMBRE DEL PRODUCTO**
- [ ] Copiar LicenseDialogOverlay (sección 6)
- [ ] Copiar LicenseDialogControl (sección 7) - **CAMBIAR PLACEHOLDER DEL SERIAL**
- [ ] Copiar LicenseButtonControl (sección 8)
- [ ] Añadir enum tag (sección 9)
- [ ] Añadir variables miembro en .h (sección 10)
- [ ] Copiar métodos del plugin (sección 11) - **CAMBIAR NOMBRE DE CLASE**
- [ ] Integrar en constructor (sección 12)
- [ ] Actualizar ProcessBlock (sección 13)
- [ ] Compilar y probar

---

## 📝 NOTAS IMPORTANTES

- El sistema usa `LicenseManager` que debe estar incluido y configurado
- El diálogo se muestra/oculta mediante la flag `mVisible`
- El overlay oscuro se gestiona automáticamente
- El botón de licencia muestra "License", "Licensed" o "Demo" según el estado
- La activación abre el navegador automáticamente si el servidor lo requiere
- El email y serial se normalizan antes de enviar al servidor
- El servidor es la fuente de verdad: se usan los valores devueltos por la API

