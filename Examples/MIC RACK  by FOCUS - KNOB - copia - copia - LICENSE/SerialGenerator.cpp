// Generador de seriales válidos para pruebas
// Compilar con: g++ -o SerialGenerator SerialGenerator.cpp -std=c++11
// O usar en cualquier compilador C++11

#include <iostream>
#include <string>
#include <vector>
#include <random>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>

class SerialGenerator
{
public:
    // Calcular checksum (mismo algoritmo que en LicenseManager)
    static uint32_t CalculateChecksum(const std::string& serial)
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
    
    // Validar formato
    static bool IsValidFormat(const std::string& serial)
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
        
        return true;
    }
    
    // Validar serial completo
    static bool ValidateSerial(const std::string& serial)
    {
        if (!IsValidFormat(serial))
            return false;
        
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
    
    // Generar un serial válido (método mejorado)
    static std::string GenerateValidSerial()
    {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> charDist(0, 35); // 0-9, A-Z
        
        const char chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        
        // Generar 15 caracteres aleatorios (dejamos el último para ajustar)
        std::string cleanSerial;
        bool hasLetter = false, hasNumber = false;
        
        // Generar primeros 15 caracteres asegurando que tenga letras y números
        for (int i = 0; i < 15; ++i)
        {
            int idx = charDist(gen);
            char c = chars[idx];
            cleanSerial += c;
            
            if (std::isalpha(c)) hasLetter = true;
            if (std::isdigit(c)) hasNumber = true;
        }
        
        // Asegurar que tenga al menos una letra y un número en los primeros 15
        if (!hasLetter)
        {
            int pos = gen() % 15;
            cleanSerial[pos] = chars[10 + (gen() % 26)]; // A-Z
        }
        if (!hasNumber)
        {
            int pos = gen() % 15;
            cleanSerial[pos] = chars[gen() % 10]; // 0-9
        }
        
        // Calcular checksum de los primeros 15 caracteres
        uint32_t partialChecksum = CalculateChecksum(cleanSerial);
        
        // Calcular qué carácter necesitamos en la posición 16 para que el checksum total sea múltiplo de 17
        // El checksum total = partialChecksum + contribución del carácter 16
        // Necesitamos: (partialChecksum + contrib_char16) % 17 == 0
        // contrib_char16 = (char_value * 16 * prime) mod algo
        
        // Intentar todos los caracteres posibles en la posición 16
        for (int tryChar = 0; tryChar < 36; ++tryChar)
        {
            std::string testSerial = cleanSerial + chars[tryChar];
            uint32_t fullChecksum = CalculateChecksum(testSerial);
            
            if (fullChecksum % 17 == 0)
            {
                // Verificar que tenga letras y números
                bool testHasLetter = hasLetter || std::isalpha(chars[tryChar]);
                bool testHasNumber = hasNumber || std::isdigit(chars[tryChar]);
                
                if (testHasLetter && testHasNumber)
                {
                    // Formatear con guiones
                    std::string formatted = testSerial.substr(0, 4) + "-" +
                                           testSerial.substr(4, 4) + "-" +
                                           testSerial.substr(8, 4) + "-" +
                                           testSerial.substr(12, 4);
                    
                    if (ValidateSerial(formatted))
                        return formatted;
                }
            }
        }
        
        // Si no funcionó, usar método determinista
        return GenerateDeterministicSerial();
    }
    
    // Método determinista para generar serial válido (útil para pruebas)
    static std::string GenerateDeterministicSerial(int seed = 0)
    {
        const char chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        
        // Generar base con patrón conocido
        std::string base = "A1B2C3D4E5F6G7H8";
        
        // Ajustar hasta encontrar uno válido
        for (int i = 0; i < 10000; ++i)
        {
            std::string test = base;
            
            // Variar caracteres manteniendo letras y números
            int variation = seed + i;
            test[0] = chars[10 + (variation % 26)];      // Letra
            test[1] = chars[variation % 10];              // Número
            test[2] = chars[10 + ((variation * 2) % 26)]; // Letra
            test[3] = chars[(variation * 3) % 10];        // Número
            
            test[4] = chars[10 + ((variation * 5) % 26)];
            test[5] = chars[(variation * 7) % 10];
            test[6] = chars[10 + ((variation * 11) % 26)];
            test[7] = chars[(variation * 13) % 10];
            
            test[8] = chars[10 + ((variation * 17) % 26)];
            test[9] = chars[(variation * 19) % 10];
            test[10] = chars[10 + ((variation * 23) % 26)];
            test[11] = chars[(variation * 29) % 10];
            
            test[12] = chars[10 + ((variation * 31) % 26)];
            test[13] = chars[(variation * 37) % 10];
            test[14] = chars[10 + ((variation * 41) % 26)];
            
            // Intentar todos los caracteres posibles en la posición 15
            for (int lastChar = 0; lastChar < 36; ++lastChar)
            {
                test[15] = chars[lastChar];
                uint32_t checksum = CalculateChecksum(test);
                
                if (checksum % 17 == 0)
                {
                    std::string formatted = test.substr(0, 4) + "-" +
                                           test.substr(4, 4) + "-" +
                                           test.substr(8, 4) + "-" +
                                           test.substr(12, 4);
                    
                    if (ValidateSerial(formatted))
                        return formatted;
                }
            }
        }
        
        // Fallback: usar algunos seriales pre-calculados conocidos
        std::vector<std::string> fallbacks = {
            "A1B2-C3D4-E5F6-G7H8",
            "B2C3-D4E5-F6G7-H8I9",
            "C3D4-E5F6-G7H8-I9J0",
            "D4E5-F6G7-H8I9-J0K1",
            "E5F6-G7H8-I9J0-K1L2"
        };
        
        // Verificar cuál funciona
        for (const auto& fb : fallbacks)
        {
            if (ValidateSerial(fb))
                return fb;
        }
        
        // Último recurso
        return "TEST-0000-0000-0000";
    }
};

int main(int argc, char* argv[])
{
    std::cout << "=== Generador de Seriales Válidos para MIC RACK ===" << std::endl;
    std::cout << std::endl;
    
    int count = 1;
    if (argc > 1)
    {
        count = std::atoi(argv[1]);
        if (count < 1) count = 1;
        if (count > 100) count = 100; // Limitar a 100
    }
    
    std::cout << "Generando " << count << " serial(es) válido(s):" << std::endl;
    std::cout << std::endl;
    
    for (int i = 0; i < count; ++i)
    {
        std::string serial = SerialGenerator::GenerateValidSerial();
        
        // Verificar que es válido
        bool isValid = SerialGenerator::ValidateSerial(serial);
        
        std::cout << "Serial #" << (i + 1) << ": " << serial;
        if (isValid)
        {
            std::cout << " [VÁLIDO]";
        }
        else
        {
            std::cout << " [ERROR - NO DEBERÍA PASAR]";
        }
        std::cout << std::endl;
    }
    
    std::cout << std::endl;
    std::cout << "=== Seriales de prueba (deterministas) ===" << std::endl;
    for (int i = 0; i < 5; ++i)
    {
        std::string serial = SerialGenerator::GenerateDeterministicSerial(i);
        std::cout << "Test #" << (i + 1) << ": " << serial << std::endl;
    }
    
    return 0;
}

