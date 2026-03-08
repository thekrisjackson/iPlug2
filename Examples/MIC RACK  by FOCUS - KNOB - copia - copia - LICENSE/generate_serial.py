#!/usr/bin/env python3
# Generador de serial válido para MIC RACK

def calculate_checksum(serial):
    """Calcula el checksum usando el mismo algoritmo que LicenseManager"""
    sum_val = 0
    prime = 31
    
    for i, c in enumerate(serial):
        value = ord(c)
        value *= (i + 1)
        sum_val += value * prime
        prime = (prime * 17 + 7) % 1000
    
    return sum_val

def validate_serial(serial):
    """Valida un serial usando el mismo algoritmo que LicenseManager"""
    if len(serial) != 19:
        return False
    
    if serial[4] != '-' or serial[9] != '-' or serial[14] != '-':
        return False
    
    clean = serial.replace('-', '')
    if len(clean) != 16:
        return False
    
    checksum = calculate_checksum(clean)
    if checksum % 17 != 0:
        return False
    
    has_letter = any(c.isalpha() for c in clean)
    has_number = any(c.isdigit() for c in clean)
    
    return has_letter and has_number

def generate_valid_serial():
    """Genera un serial válido"""
    chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    
    # Probar diferentes combinaciones
    for a in range(36):
        for b in range(36):
            # Crear base con patrón conocido
            base = chars[a] + chars[b] + "CR" + "ACK" + "202" + "4FOC"
            
            # Ajustar para tener 16 caracteres
            # Necesitamos: XXXX-XXXX-XXXX-XXXX
            # Vamos a construir: [a][b]XX-XXXX-XXXX-XXXX
            
            # Generar los caracteres faltantes
            for c in range(36):
                for d in range(36):
                    for e in range(36):
                        for f in range(36):
                            test_base = chars[a] + chars[b] + chars[c] + chars[d] + \
                                       "ACK" + chars[e] + chars[f] + "2" + \
                                       "202" + chars[(a+b) % 36] + chars[(c+d) % 36] + "4" + \
                                       "FOC"
                            
                            # Ajustar último carácter
                            for last in range(36):
                                test = test_base[:15] + chars[last]
                                
                                checksum = calculate_checksum(test)
                                if checksum % 17 == 0:
                                    formatted = test[0:4] + "-" + test[4:8] + "-" + test[8:12] + "-" + test[12:16]
                                    if validate_serial(formatted):
                                        return formatted
                            
                            # Limitar búsqueda
                            if e > 10:
                                break
                        if f > 10:
                            break
                    if c > 5:
                        break
                if d > 5:
                    break
            if b > 5:
                break
        if a > 5:
            break
    
    # Método más directo: usar patrón conocido y ajustar
    patterns = [
        "M1CRACK202024FOC",
        "A1B2C3D4E5F6G7H8",
        "FOCUS2024MICRACK",
        "TEST1234ABCDEFGH"
    ]
    
    for pattern in patterns:
        if len(pattern) == 16:
            # Ajustar último carácter
            for last in range(36):
                test = pattern[:15] + chars[last]
                checksum = calculate_checksum(test)
                if checksum % 17 == 0:
                    formatted = test[0:4] + "-" + test[4:8] + "-" + test[8:12] + "-" + test[12:16]
                    if validate_serial(formatted):
                        return formatted
    
    return None

# Método más eficiente: generar 15 caracteres y ajustar el último
def generate_smart():
    chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    
    # Generar 15 caracteres asegurando letras y números
    import random
    import time
    base_seed = int(time.time())
    
    for attempt in range(1000):
        random.seed(base_seed + attempt)  # Semilla diferente cada vez
        # Generar base
        base = ""
        has_letter = False
        has_number = False
        
        for i in range(15):
            c = chars[random.randint(0, 35)]
            base += c
            if c.isalpha():
                has_letter = True
            if c.isdigit():
                has_number = True
        
        # Asegurar que tenga letras y números
        if not has_letter:
            base = base[:14] + chars[random.randint(10, 35)]
        if not has_number:
            base = base[:13] + chars[random.randint(0, 9)] + base[14:]
        
        # Ajustar último carácter
        for last in range(36):
            test = base + chars[last]
            checksum = calculate_checksum(test)
            if checksum % 17 == 0:
                formatted = test[0:4] + "-" + test[4:8] + "-" + test[8:12] + "-" + test[12:16]
                if validate_serial(formatted):
                    return formatted
    
    return None

if __name__ == "__main__":
    import sys
    import io
    
    # Configurar encoding para Windows
    if sys.platform == 'win32':
        sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding='utf-8')
    
    print("Generando serial valido...")
    serial = generate_smart()
    
    if serial:
        print(f"\nSerial valido encontrado:")
        print(f"  {serial}")
        print(f"\nVerificacion:")
        checksum = calculate_checksum(serial.replace('-', ''))
        print(f"  Checksum: {checksum}")
        print(f"  Checksum % 17: {checksum % 17}")
        print(f"  Valido: {validate_serial(serial)}")
    else:
        print("No se pudo generar un serial valido. Usa el generador C++.")

