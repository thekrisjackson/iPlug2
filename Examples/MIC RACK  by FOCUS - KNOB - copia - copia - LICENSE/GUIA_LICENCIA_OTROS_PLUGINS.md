# Guía: Aplicar Sistema de Licencia a Otros Plugins

Esta guía explica cómo integrar el sistema de licencia serial en otros plugins de iPlug2.

## Archivos Necesarios

### 1. Archivos a Copiar

Copia estos archivos desde este proyecto a tu nuevo plugin:

- `LicenseManager.h` - Header del gestor de licencias
- `LicenseManager.cpp` - Implementación del gestor de licencias
- `generate_serial.py` - Script para generar seriales válidos (opcional)

### 2. Modificaciones en tu Plugin

#### Paso 1: Agregar LicenseManager a tu proyecto

1. **Copia los archivos:**
   ```
   LicenseManager.h → [tu_proyecto]/LicenseManager.h
   LicenseManager.cpp → [tu_proyecto]/LicenseManager.cpp
   ```

2. **Agrega LicenseManager.cpp al proyecto:**
   - En Visual Studio: Click derecho en el proyecto → Add → Existing Item → Selecciona `LicenseManager.cpp`
   - O edita el `.vcxproj` manualmente y agrega:
     ```xml
     <ClCompile Include="LicenseManager.cpp" />
     ```

#### Paso 2: Modificar el Header del Plugin (ej: `IPlugEffect.h`)

1. **Agrega los tags de control en el enum `ECtrlTags`:**
   ```cpp
   enum ECtrlTags
   {
     // ... tus tags existentes ...
     kCtrlTagLicenseDialog,
     kCtrlTagLicenseDemoBtn,
     kCtrlTagLicenseActivateBtn
   };
   ```

2. **Agrega el método `OnUIOpen()` si no existe:**
   ```cpp
   class IPlugEffect final : public Plugin
   {
   public:
     // ... constructor y otros métodos ...
     
   #if IPLUG_EDITOR
     void OnUIOpen() override;
   #endif
   };
   ```

#### Paso 3: Modificar el Source del Plugin (ej: `IPlugEffect.cpp`)

1. **Incluye los headers necesarios al inicio:**
   ```cpp
   #include "IPlugEffect.h"
   #include "IPlug_include_in_plug_src.h"
   #include "LicenseManager.h"  // <-- Agregar esto
   
   // ... otros includes ...
   ```

2. **Copia las funciones helper (antes de las clases):**
   ```cpp
   #ifdef OS_WIN
   #include <windows.h>
   
   static std::string GetClipboardText()
   {
     if (!OpenClipboard(nullptr))
       return "";
     
     HANDLE hData = GetClipboardData(CF_TEXT);
     if (!hData)
     {
       CloseClipboard();
       return "";
     }
     
     char* pszText = static_cast<char*>(GlobalLock(hData));
     if (!pszText)
     {
       CloseClipboard();
       return "";
     }
     
     std::string text(pszText);
     GlobalUnlock(hData);
     CloseClipboard();
     return text;
   }
   #else
   // Implementación para macOS/Linux si es necesario
   static std::string GetClipboardText() { return ""; }
   #endif
   
   static std::string FormatSerial(const std::string& input)
   {
     std::string result;
     for (char c : input)
     {
       if (std::isalnum(c))
         result += std::toupper(c);
     }
     
     // Formatear como XXXX-XXXX-XXXX-XXXX
     if (result.length() > 16)
       result = result.substr(0, 16);
     
     std::string formatted;
     for (size_t i = 0; i < result.length(); ++i)
     {
       if (i > 0 && (i % 4 == 0))
         formatted += '-';
       formatted += result[i];
     }
     
     if (formatted.length() > 19)
       formatted = formatted.substr(0, 19);
     
     return formatted;
   }
   ```

3. **Copia la clase `SimpleLicenseDialog` completa:**
   - Busca en `IPlugEffect.cpp` la clase `SimpleLicenseDialog` (líneas ~371-710)
   - Copia toda la clase y pégala en tu archivo antes de la función `IPlugEffect::IPlugEffect()`

4. **En el constructor del plugin (donde se crea la UI):**
   ```cpp
   mLayoutFunc = [&](IGraphics* g)
   {
     // ... tu código de UI existente ...
     
     // ===== Simple License Dialog (initially hidden) =====
     auto* licenseDialog = new SimpleLicenseDialog(c, this);
     g->AttachControl(licenseDialog, (int)kCtrlTagLicenseDialog);
     g->HideControl((int)kCtrlTagLicenseDialog, true);
   };
   ```

5. **Implementa `OnUIOpen()`:**
   ```cpp
   void IPlugEffect::OnUIOpen()
   {
     LicenseManager& lm = LicenseManager::GetInstance();
     lm.LoadSerial(static_cast<Plugin*>(this));
     
     // Only show dialog if not licensed AND not in demo mode
     if (!lm.IsLicensed() && !lm.IsDemoMode())
     {
       if (GetUI())
       {
         GetUI()->HideControl((int)kCtrlTagLicenseDialog, false);
         GetUI()->SetAllControlsDirty();
       }
     }
   }
   ```

6. **Agrega verificación de licencia en `ProcessBlock()`:**
   ```cpp
   void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
   {
     // Verificar licencia antes de procesar
     LicenseManager& lm = LicenseManager::GetInstance();
     if (!lm.IsLicensed())
     {
       // Sin licencia - pasar silencio
       const int nOut = NOutChansConnected();
       for (int s = 0; s < nFrames; ++s)
       {
         if (nOut > 0) outputs[0][s] = 0.0;
         if (nOut > 1) outputs[1][s] = 0.0;
       }
       return;
     }
     
     // ... resto de tu procesamiento de audio ...
   }
   ```

#### Paso 4: Personalizar (Opcional)

1. **Cambiar el nombre del archivo de licencia:**
   En `LicenseManager.cpp`, línea ~146:
   ```cpp
   stored.Append("micrack_license.txt");  // Cambia "micrack" por el nombre de tu plugin
   ```

2. **Cambiar el título del diálogo:**
   En `SimpleLicenseDialog::Draw()`, línea ~430:
   ```cpp
   "LICENSE REQUIRED",  // Cambia el texto si quieres
   ```

3. **Ajustar el algoritmo de validación:**
   Si quieres un algoritmo diferente, modifica `LicenseManager::ValidateSerial()` y `LicenseManager::CalculateChecksum()`.

## Verificación

1. **Compila el proyecto** - Debe compilar sin errores
2. **Ejecuta el plugin** - Debe mostrar el diálogo de licencia si no hay serial
3. **Prueba con un serial válido:**
   - Genera uno con: `python generate_serial.py`
   - O usa: `WC9O-A4AA-D51P-7Q1M` (serial de prueba)

## Notas Importantes

- El sistema guarda el serial en: `AppSupportPath/micrack_license.txt`
- El modo demo se activa con el botón DEMO o la tecla ESC
- El serial se valida con checksum (múltiplo de 17)
- El formato del serial es: `XXXX-XXXX-XXXX-XXXX` (16 caracteres alfanuméricos)

## Solución de Problemas

- **Error de compilación:** Asegúrate de que `LicenseManager.cpp` esté en el proyecto
- **El diálogo no aparece:** Verifica que `OnUIOpen()` esté implementado y llamado
- **El serial no se guarda:** Verifica permisos de escritura en `AppSupportPath`
- **El plugin no procesa audio:** Verifica que la verificación de licencia en `ProcessBlock()` esté correcta

## Personalización Avanzada

Si quieres cambiar el algoritmo de validación, edita:
- `LicenseManager::ValidateSerial()` - Reglas de validación
- `LicenseManager::CalculateChecksum()` - Algoritmo de checksum
- `LicenseManager::IsValidSerialFormat()` - Formato del serial

¡Listo! Tu plugin ahora tiene el mismo sistema de licencia.

