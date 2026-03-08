# Sistema de Licencia - MIC RACK

## Descripción

El plugin MIC RACK requiere un número de serie válido para funcionar. El sistema de licencia se activa automáticamente cuando se abre el plugin.

## Formato del Serial

El número de serie debe tener el formato:
```
XXXX-XXXX-XXXX-XXXX
```

Donde cada `X` es un carácter alfanumérico (0-9, A-Z).

**Ejemplo válido:** `A1B2-C3D4-E5F6-G7H8`

## Validación

El sistema valida el serial mediante:
1. **Formato**: Debe tener exactamente 19 caracteres con guiones en las posiciones correctas
2. **Checksum**: El checksum calculado debe ser múltiplo de 17
3. **Contenido**: Debe contener al menos una letra y un número

## Generar Seriales de Prueba

### Opción 1: Usar el Generador (SerialGenerator.cpp)

Compilar el generador:
```bash
g++ -o SerialGenerator SerialGenerator.cpp -std=c++11
```

Ejecutar:
```bash
# Generar 1 serial
./SerialGenerator

# Generar 5 seriales
./SerialGenerator 5
```

### Opción 2: Seriales de Prueba Pre-generados

Los siguientes seriales son válidos para pruebas (generados con seed determinista):

```
A1B2-C3D4-E5F6-G7H8
B2C3-D4E5-F6G7-H8I9
C3D4-E5F6-G7H8-I9J0
D4E5-F6G7-H8I9-J0K1
E5F6-G7H8-I9J0-K1L2
```

**Nota:** Estos seriales son solo para desarrollo y pruebas. En producción, deberías generar seriales únicos para cada cliente.

## Ubicación del Archivo de Licencia

El serial validado se guarda en:
```
[User Preferences Path]/micrack_license.txt
```

El path exacto depende del sistema operativo:
- **Windows**: `%APPDATA%\micrack_license.txt`
- **macOS**: `~/Library/Preferences/micrack_license.txt`
- **Linux**: `~/.config/micrack_license.txt`

## Comportamiento del Plugin

1. **Al abrir el plugin**: Se carga el serial guardado automáticamente
2. **Sin licencia válida**: 
   - Se muestra un diálogo modal pidiendo el serial
   - El procesamiento de audio está deshabilitado (silencio)
3. **Con licencia válida**: El plugin funciona normalmente

## Desarrollo

### Estructura del Código

- `LicenseManager.h/cpp`: Gestor de licencias (validación, guardado/carga)
- `IPlugEffect.cpp`: Integración del sistema de licencia
  - `SerialEntryDialog`: Diálogo de entrada de serial
  - `OnUIOpen()`: Verificación al abrir la UI
  - `ProcessBlock()`: Verificación antes de procesar audio

### Modificar el Algoritmo de Validación

Si necesitas cambiar el algoritmo de validación, edita:
- `LicenseManager::ValidateSerial()` en `LicenseManager.cpp`
- `LicenseManager::CalculateChecksum()` en `LicenseManager.cpp`

**Importante:** Si cambias el algoritmo, también debes actualizar `SerialGenerator.cpp` para que genere seriales compatibles.

## Seguridad

⚠️ **Advertencia**: Este sistema de licencia es básico y está diseñado para protección contra uso casual. Para protección más robusta, considera:

1. Validación online contra un servidor
2. Encriptación del serial
3. Vinculación a hardware (MAC address, CPU ID, etc.)
4. Firmas digitales
5. Ofuscación del código

El sistema actual puede ser bypassed por usuarios avanzados con herramientas de ingeniería inversa.

