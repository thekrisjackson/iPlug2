# gen_serial.py
import sys

SALT = "F1-Audio-2025"  # ¡cámbialo por el tuyo!

def fnv1a32(bs):
    h = 2166136261
    for b in bs:
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h

def serial_for_email(email):
    e = email.upper().encode('utf-8')
    h1 = fnv1a32(e + b"|" + SALT.encode())
    h2 = fnv1a32(e + b"|" + SALT.encode() + b"|X")
    blocks = [
        (h1 >> 0) & 0xFFFFF,
        (h1 >> 12) & 0xFFFFF,
        (h2 >> 4) & 0xFFFFF,
        (h2 >> 16) & 0xFFFFF,
    ]
    return "-".join(f"{b:05X}" for b in blocks)

if __name__ == "__main__":
    if len(sys.argv) != 2:
        print("uso: python gen_serial.py email@dominio.com")
        sys.exit(1)
    print(serial_for_email(sys.argv[1]))
