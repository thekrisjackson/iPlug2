// Script rápido para obtener un serial válido
#include <iostream>
#include <string>
#include <cstdint>
#include <cctype>
#include <algorithm>

uint32_t CalculateChecksum(const std::string& serial)
{
    uint32_t sum = 0;
    uint32_t prime = 31;
    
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

bool ValidateSerial(const std::string& serial)
{
    if (serial.length() != 19)
        return false;
    
    if (serial[4] != '-' || serial[9] != '-' || serial[14] != '-')
        return false;
    
    for (size_t i = 0; i < serial.length(); ++i)
    {
        if (i == 4 || i == 9 || i == 14)
            continue;
        if (!std::isalnum(serial[i]))
            return false;
    }
    
    std::string cleanSerial = serial;
    cleanSerial.erase(std::remove(cleanSerial.begin(), cleanSerial.end(), '-'), cleanSerial.end());
    
    if (cleanSerial.length() != 16)
        return false;
    
    uint32_t checksum = CalculateChecksum(cleanSerial);
    if (checksum % 17 != 0)
        return false;
    
    bool hasLetter = false, hasNumber = false;
    for (char c : cleanSerial)
    {
        if (std::isalpha(c)) hasLetter = true;
        if (std::isdigit(c)) hasNumber = true;
    }
    
    return hasLetter && hasNumber;
}

int main()
{
    // Intentar generar un serial válido
    const char chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    
    // Probar diferentes combinaciones
    for (int a = 0; a < 36; ++a)
    for (int b = 0; b < 36; ++b)
    for (int c = 0; c < 36; ++c)
    for (int d = 0; d < 36; ++d)
    {
        // Construir base
        std::string base;
        base += chars[a];
        base += chars[b];
        base += chars[c];
        base += chars[d];
        base += "A1B2C3D4E5F6G7"; // Asegurar letras y números
        
        // Intentar todos los caracteres en la última posición
        for (int last = 0; last < 36; ++last)
        {
            std::string test = base;
            test[15] = chars[last];
            
            uint32_t checksum = CalculateChecksum(test);
            if (checksum % 17 == 0)
            {
                std::string formatted = test.substr(0, 4) + "-" +
                                      test.substr(4, 4) + "-" +
                                      test.substr(8, 4) + "-" +
                                      test.substr(12, 4);
                
                if (ValidateSerial(formatted))
                {
                    std::cout << formatted << std::endl;
                    return 0;
                }
            }
        }
        
        // Limitar búsqueda para no tardar mucho
        if (a > 5) break;
    }
    
    // Si no encontró, usar método más directo
    std::string test = "M1CR-ACK2-0202-4FOC";
    std::string clean = "M1CRACK202024FOC";
    
    // Ajustar último carácter
    for (int i = 0; i < 36; ++i)
    {
        clean[15] = chars[i];
        uint32_t cs = CalculateChecksum(clean);
        if (cs % 17 == 0)
        {
            std::string fmt = clean.substr(0, 4) + "-" +
                             clean.substr(4, 4) + "-" +
                             clean.substr(8, 4) + "-" +
                             clean.substr(12, 4);
            std::cout << fmt << std::endl;
            return 0;
        }
    }
    
    return 1;
}

