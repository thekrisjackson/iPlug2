// Script para generar un serial válido para "micracknogain"
#include <iostream>
#include <string>
#include <cctype>
#include <algorithm>
#include <random>

uint32_t CalculateChecksum(const std::string& pluginId, const std::string& serial)
{
  uint32_t sum = 0;
  uint32_t prime = 31;
  
  // Incluir el PluginID en el checksum
  for (char c : pluginId)
  {
    sum += static_cast<uint32_t>(c) * prime;
    prime = (prime * 17 + 7) % 1000;
  }
  
  for (size_t i = 0; i < serial.length(); ++i)
  {
    char c = serial[i];
    uint32_t value = static_cast<uint32_t>(c);
    value *= (i + 1);
    sum += value * prime;
    prime = (prime * 17 + 7) % 1000;
  }
  
  return sum;
}

bool ValidateSerial(const std::string& pluginId, const std::string& serial)
{
  if (serial.length() != 19)
    return false;
  
  if (serial[4] != '-' || serial[9] != '-' || serial[14] != '-')
    return false;
  
  std::string cleanSerial = serial;
  cleanSerial.erase(std::remove(cleanSerial.begin(), cleanSerial.end(), '-'), cleanSerial.end());
  
  if (cleanSerial.length() != 16)
    return false;
  
  bool hasLetter = false, hasNumber = false;
  for (char c : cleanSerial)
  {
    if (std::isalnum(c))
    {
      if (std::isalpha(c)) hasLetter = true;
      if (std::isdigit(c)) hasNumber = true;
    }
    else
      return false;
  }
  
  if (!hasLetter || !hasNumber)
    return false;
  
  uint32_t checksum = CalculateChecksum(pluginId, cleanSerial);
  return (checksum % 17 == 0);
}

std::string FormatSerial(const std::string& input)
{
  std::string result;
  for (char c : input)
  {
    if (std::isalnum(c))
      result += std::toupper(c);
  }
  
  if (result.length() > 16)
    result = result.substr(0, 16);
  
  std::string formatted;
  for (size_t i = 0; i < result.length(); ++i)
  {
    if (i > 0 && (i % 4 == 0))
      formatted += '-';
    formatted += result[i];
  }
  
  return formatted;
}

int main()
{
  const std::string pluginId = "micracknogain";
  std::mt19937 rng(12345); // Semilla fija para reproducibilidad
  
  std::string chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  std::uniform_int_distribution<size_t> dist(0, chars.length() - 1);
  
  std::cout << "Generando seriales válidos para '" << pluginId << "'...\n\n";
  
  int found = 0;
  for (int attempt = 0; attempt < 100000 && found < 5; ++attempt)
  {
    // Generar 16 caracteres alfanuméricos
    std::string serial;
    for (int i = 0; i < 16; ++i)
    {
      serial += chars[dist(rng)];
    }
    
    // Formatear
    std::string formatted = FormatSerial(serial);
    
    // Validar
    if (ValidateSerial(pluginId, formatted))
    {
      uint32_t chk = CalculateChecksum(pluginId, serial);
      std::cout << "Serial válido encontrado: " << formatted << std::endl;
      std::cout << "  Checksum: " << chk << " (múltiplo de 17)\n\n";
      found++;
    }
  }
  
  if (found == 0)
  {
    std::cout << "No se encontraron seriales válidos con búsqueda aleatoria.\n";
    std::cout << "Intentando búsqueda más exhaustiva...\n\n";
    
    // Búsqueda más exhaustiva
    for (int i = 0; i < 1000000 && found < 3; ++i)
    {
      std::string serial;
      for (int j = 0; j < 16; ++j)
      {
        serial += chars[dist(rng)];
      }
      
      std::string formatted = FormatSerial(serial);
      if (ValidateSerial(pluginId, formatted))
      {
        std::cout << "Serial válido: " << formatted << std::endl;
        found++;
      }
    }
  }
  
  if (found == 0)
  {
    std::cout << "Usa Python para generar seriales (más rápido).\n";
  }
  
  return 0;
}

