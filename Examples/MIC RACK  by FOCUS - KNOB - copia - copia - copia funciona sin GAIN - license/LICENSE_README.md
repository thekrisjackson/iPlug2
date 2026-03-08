# Sistema de Licencia - Plugin con ID Único

Este plugin ahora tiene un sistema de licencia con un **ID único** que hace que cada plugin requiera su propia combinación de serial.

## Características

- **ID único por plugin**: Cada plugin tiene su propio `PLUGIN_LICENSE_ID` definido en `config.h`
- **Seriales específicos**: Los seriales generados para un plugin NO funcionarán en otro plugin
- **Archivo de licencia separado**: Cada plugin guarda su licencia en un archivo diferente
- **Validación única**: El checksum incluye el PluginID, garantizando seriales únicos

## Configuración

El ID del plugin está definido en `config.h`:

```cpp
#define PLUGIN_LICENSE_ID      "micracknogain"    // Nombre único para este plugin
```

**IMPORTANTE**: Cambia este ID para cada uno de tus 4 plugins. Por ejemplo:
- Plugin 1: `"micracknogain"`
- Plugin 2: `"micrackplugin2"`  
- Plugin 3: `"micrackplugin3"`
- Plugin 4: `"micrackplugin4"`

## Archivo de Licencia

El sistema guarda la licencia en:
- Windows: `%APPDATA%\micracknogain_license.txt` (o el nombre que definas)
- macOS: `~/Library/Application Support/micracknogain_license.txt`
- Linux: `~/.config/micracknogain_license.txt`

## Uso

1. **Al abrir el plugin**: Si no hay licencia válida, aparece un diálogo
2. **Modo DEMO**: Click en "DEMO" o presiona ESC para usar en modo demo (audio silenciado)
3. **Activar licencia**: Ingresa un serial válido en formato `XXXX-XXXX-XXXX-XXXX` y click en "ACTIVATE"
4. **Pegar serial**: Click en el campo de texto y presiona Ctrl+V para pegar desde clipboard

## Generar Seriales

Para generar seriales válidos para ESTE plugin específico, necesitas un generador que incluya el `PLUGIN_LICENSE_ID` en el cálculo del checksum.

**Nota**: Un serial generado para un plugin NO funcionará en otro plugin porque el checksum incluye el PluginID único.

## Validación de Serial

El algoritmo de validación:
1. Formato: `XXXX-XXXX-XXXX-XXXX` (19 caracteres)
2. Checksum incluye el `PLUGIN_LICENSE_ID`
3. El checksum debe ser múltiplo de 17
4. Debe tener al menos una letra y un número

## Aplicar a Otros Plugins

Para aplicar este sistema a tus otros 3 plugins:

1. **Copia estos archivos**:
   - `LicenseManager.h`
   - `LicenseManager.cpp`

2. **Modifica `config.h`**:
   ```cpp
   #define PLUGIN_LICENSE_ID      "nombre_unico_plugin2"  // DIFERENTE para cada plugin
   ```

3. **Agrega a `IPlugEffect.h`**:
   - Los tags `kCtrlTagLicenseDialog`, etc. en `ECtrlTags`
   - Los métodos `OnUIOpen()` y `RefreshLicenseUI()`

4. **Modifica `IPlugEffect.cpp`**:
   - Incluye `LicenseManager.h` y `config.h`
   - Copia las funciones helper `GetClipboardText()` y `FormatSerial()`
   - Copia la clase `SimpleLicenseDialog`
   - Inicializa `LicenseManager` en el constructor con `lm.Initialize(PLUGIN_LICENSE_ID)`
   - Agrega el diálogo al `mLayoutFunc`
   - Implementa `OnUIOpen()` y `RefreshLicenseUI()`
   - Agrega verificación de licencia en `ProcessBlock()`

5. **Agrega `LicenseManager.cpp` al proyecto** (en Visual Studio o tu IDE)

## Notas Importantes

- Cada plugin tiene su propio archivo de licencia (no se comparten)
- Los seriales de un plugin NO funcionan en otro
- El modo demo permite usar el plugin sin licencia (pero con audio silenciado)
- La validación del serial incluye el PluginID en el cálculo

