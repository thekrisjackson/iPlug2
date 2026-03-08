#pragma once

#include <string>
#include "IPlug_include_in_plug_hdr.h"

class LicenseManager
{
public:
  static LicenseManager& GetInstance();
  
  // Inicializar con ID único del plugin (debe ser diferente para cada plugin)
  void Initialize(const std::string& pluginLicenseId);
  
  // Validar un serial
  bool ValidateSerial(const std::string& serial);
  
  // Obtener el serial guardado
  std::string GetStoredSerial() const;
  
  // Guardar un serial validado (requiere instancia del plugin para guardar)
  bool StoreSerial(const std::string& serial, iplug::Plugin* plugin = nullptr);
  
  // Verificar si hay una licencia válida
  bool IsLicensed() const;
  
  // Verificar si está en modo demo
  bool IsDemoMode() const;
  
  // Activar modo demo
  void SetDemoMode(bool enabled);
  
  // Limpiar la licencia guardada
  void ClearLicense(iplug::Plugin* plugin = nullptr);
  
  // Cargar serial desde preferencias (requiere instancia del plugin)
  void LoadSerial(iplug::Plugin* plugin);
  
private:
  LicenseManager() = default;
  ~LicenseManager() = default;
  LicenseManager(const LicenseManager&) = delete;
  LicenseManager& operator=(const LicenseManager&) = delete;
  
  std::string mPluginLicenseId; // ID único para este plugin
  std::string mStoredSerial;
  bool mIsLicensed = false;
  bool mIsDemoMode = false;
  
  // Algoritmo de validación de serial
  // Formato: XXXX-XXXX-XXXX-XXXX (16 caracteres + 3 guiones)
  // El serial debe pasar una verificación de checksum que incluye el PluginID
  bool IsValidSerialFormat(const std::string& serial) const;
  uint32_t CalculateChecksum(const std::string& serial) const;
  
  // Guardar serial en preferencias
  void SaveSerial(const std::string& serial, iplug::Plugin* plugin);
  
  // Obtener nombre del archivo de licencia basado en PluginID
  std::string GetLicenseFileName() const;
};

