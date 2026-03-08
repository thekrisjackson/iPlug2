#!/usr/bin/env python3
# Generador de serial válido para "micracknogain"

import random
import string

PLUGIN_ID = "micracknogain"

def calculate_checksum(plugin_id, serial):
    """Calcula el checksum usando el mismo algoritmo que LicenseManager"""
    sum_val = 0
    prime = 31
    
    # Incluir el PluginID en el checksum
    for c in plugin_id:
        sum_val += ord(c) * prime
        prime = (prime * 17 + 7) % 1000
    
    # Calcular checksum del serial
    for i, c in enumerate(serial):
        value = ord(c)
        value *= (i + 1)
        sum_val += value * prime
        prime = (prime * 17 + 7) % 1000
    
    return sum_val

def validate_serial(plugin_id, serial):
    """Valida un serial usando el mismo algoritmo que LicenseManager"""
    if len(serial) != 19:
        return False
    
    if serial[4] != '-' or serial[9] != '-' or serial[14] != '-':
        return False
    
    clean = serial.replace('-', '')
    if len(clean) != 16:
        return False
    
    # Verificar que todos sean alfanuméricos
    if not clean.isalnum():
        return False
    
    # Verificar que tenga al menos una letra y un número
    has_letter = any(c.isalpha() for c in clean)
    has_number = any(c.isdigit() for c in clean)
    if not (has_letter and has_number):
        return False
    
    checksum = calculate_checksum(plugin_id, clean)
    return (checksum % 17 == 0)

def format_serial(input_str):
    """Formatea el serial como XXXX-XXXX-XXXX-XXXX"""
    result = ''.join(c.upper() for c in input_str if c.isalnum())[:16]
    formatted = ''
    for i, c in enumerate(result):
        if i > 0 and (i % 4 == 0):
            formatted += '-'
        formatted += c
    return formatted

def generate_valid_serial():
    """Genera un serial válido"""
    chars = string.digits + string.ascii_uppercase
    random.seed(42)  # Semilla para reproducibilidad
    
    print(f"Generando seriales válidos para '{PLUGIN_ID}'...\n")
    
    found = 0
    max_attempts = 200000
    
    for attempt in range(max_attempts):
        # Generar 16 caracteres alfanuméricos
        serial_chars = ''.join(random.choice(chars) for _ in range(16))
        formatted = format_serial(serial_chars)
        
        if validate_serial(PLUGIN_ID, formatted):
            checksum = calculate_checksum(PLUGIN_ID, serial_chars)
            print(f"✓ Serial válido encontrado: {formatted}")
            print(f"  Checksum: {checksum} (múltiplo de 17: {checksum // 17} × 17 = {checksum})\n")
            found += 1
            
            if found >= 3:
                break
    
    if found == 0:
        print("No se encontraron seriales válidos. Aumentando intentos...\n")
        # Búsqueda más exhaustiva
        for attempt in range(500000):
            serial_chars = ''.join(random.choice(chars) for _ in range(16))
            formatted = format_serial(serial_chars)
            
            if validate_serial(PLUGIN_ID, formatted):
                checksum = calculate_checksum(PLUGIN_ID, serial_chars)
                print(f"✓ Serial válido: {formatted}")
                print(f"  Checksum: {checksum}\n")
                found += 1
                if found >= 3:
                    break
    
    return found

if __name__ == "__main__":
    found = generate_valid_serial()
    if found == 0:
        print("No se pudieron generar seriales válidos.")
        print("El algoritmo puede requerir una búsqueda más exhaustiva.")

