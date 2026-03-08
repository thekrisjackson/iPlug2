#include "LicenseManager.h"
#include "IPlug_include_in_plug_hdr.h"
#include "IPlugPaths.h"
#include "wdlstring.h"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <iomanip>
#include <cstdio>

LicenseManager& LicenseManager::GetInstance()
{
  static LicenseManager instance;
  return instance;
}

void LicenseManager::Initialize(const std::string& pluginLicenseId)
{
  mPluginLicenseId = pluginLicenseId;
}

std::string LicenseManager::GetLicenseFileName() const
{
  return mPluginLicenseId + "_license.txt";
}

bool LicenseManager::ValidateSerial(const std::string& serial)
{
  if (mPluginLicenseId.empty())
    return false; // Debe inicializarse primero
  
  if (!IsValidSerialFormat(serial))
    return false;
  
  // Calcular checksum del serial (sin guiones)
  std::string cleanSerial = serial;
  cleanSerial.erase(std::remove(cleanSerial.begin(), cleanSerial.end(), '-'), cleanSerial.end());
  
  if (cleanSerial.length() != 16)
    return false;
  
  // Algoritmo de validación que incluye el PluginID
  // Esto hace que cada plugin tenga sus propios seriales válidos
  uint32_t checksum = CalculateChecksum(cleanSerial);
  
  // El checksum debe ser múltiplo de un número primo (ej: 17)
  // Pero también verificamos que incluya el PluginID en el cálculo
  if (checksum % 17 != 0)
    return false;
  
  // Verificar que tenga al menos una letra y un número
  bool hasLetter = false, hasNumber = false;
  for (char c : cleanSerial)
  {
    if (std::isalpha(c)) hasLetter = true;
    if (std::isdigit(c)) hasNumber = true;
  }
  
  if (!hasLetter || !hasNumber)
    return false;
  
  // Serial válido para este plugin
  return true;
}

bool LicenseManager::IsValidSerialFormat(const std::string& serial) const
{
  // Formato esperado: XXXX-XXXX-XXXX-XXXX (19 caracteres total)
  if (serial.length() != 19)
    return false;
  
  // Verificar posiciones de guiones
  if (serial[4] != '-' || serial[9] != '-' || serial[14] != '-')
    return false;
  
  // Verificar que los demás caracteres sean alfanuméricos
  for (size_t i = 0; i < serial.length(); ++i)
  {
    if (i == 4 || i == 9 || i == 14)
      continue; // Skip guiones
    
    if (!std::isalnum(serial[i]))
      return false;
  }
  
  return true;
}

uint32_t LicenseManager::CalculateChecksum(const std::string& serial) const
{
  uint32_t sum = 0;
  uint32_t prime = 31; // Número primo para el hash
  
  // Incluir el PluginID en el checksum para que cada plugin tenga seriales únicos
  for (char c : mPluginLicenseId)
  {
    sum += static_cast<uint32_t>(c) * prime;
    prime = (prime * 17 + 7) % 1000;
  }
  
  for (size_t i = 0; i < serial.length(); ++i)
  {
    char c = serial[i];
    uint32_t value = static_cast<uint32_t>(c);
    
    // Aplicar pesos diferentes según posición
    value *= (i + 1);
    sum += value * prime;
    prime = (prime * 17 + 7) % 1000; // Variar el primo
  }
  
  return sum;
}

std::string LicenseManager::GetStoredSerial() const
{
  return mStoredSerial;
}

bool LicenseManager::StoreSerial(const std::string& serial, iplug::Plugin* plugin)
{
  if (!ValidateSerial(serial))
    return false;
  
  mStoredSerial = serial;
  mIsLicensed = true;
  mIsDemoMode = false; // IMPORTANT: Disable demo mode when a valid serial is stored
  if (plugin)
    SaveSerial(serial, plugin);
  return true;
}

bool LicenseManager::IsLicensed() const
{
  return mIsLicensed && !mStoredSerial.empty();
}

bool LicenseManager::IsDemoMode() const
{
  return mIsDemoMode;
}

void LicenseManager::SetDemoMode(bool enabled)
{
  mIsDemoMode = enabled;
}

void LicenseManager::ClearLicense(iplug::Plugin* plugin)
{
  mStoredSerial.clear();
  mIsLicensed = false;
  if (plugin)
    SaveSerial("", plugin); // Limpiar preferencias
}

void LicenseManager::LoadSerial(iplug::Plugin* plugin)
{
  if (!plugin || mPluginLicenseId.empty())
    return;
  
  // Cargar desde preferencias del plugin usando AppSupportPath
  WDL_String stored;
  iplug::AppSupportPath(stored, false); // false = user folder, not system
  
  // Construir ruta al archivo de licencia usando el PluginID único
  stored.Append(GetLicenseFileName().c_str());
  
  // Intentar leer el archivo
  FILE* f = fopen(stored.Get(), "r");
  if (f)
  {
    char buffer[256] = {0};
    if (fgets(buffer, sizeof(buffer), f))
    {
      std::string loadedSerial = buffer;
      // Limpiar newlines
      loadedSerial.erase(std::remove(loadedSerial.begin(), loadedSerial.end(), '\n'), loadedSerial.end());
      loadedSerial.erase(std::remove(loadedSerial.begin(), loadedSerial.end(), '\r'), loadedSerial.end());
      
      if (ValidateSerial(loadedSerial))
      {
        mStoredSerial = loadedSerial;
        mIsLicensed = true;
        mIsDemoMode = false; // IMPORTANT: Disable demo mode when loading a valid serial
      }
    }
    fclose(f);
  }
  else
  {
    // No hay archivo de licencia, está en modo no-licenciado
    mStoredSerial.clear();
    mIsLicensed = false;
  }
}

void LicenseManager::SaveSerial(const std::string& serial, iplug::Plugin* plugin)
{
  if (!plugin || mPluginLicenseId.empty())
    return;
  
  WDL_String path;
  iplug::AppSupportPath(path, false); // false = user folder, not system
  path.Append(GetLicenseFileName().c_str());
  
  FILE* f = fopen(path.Get(), "w");
  if (f)
  {
    fprintf(f, "%s", serial.c_str());
    fclose(f);
  }
}

