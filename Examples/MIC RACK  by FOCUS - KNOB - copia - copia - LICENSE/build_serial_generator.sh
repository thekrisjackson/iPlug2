#!/bin/bash
# Script para compilar el generador de seriales en Linux/macOS

echo "Compilando SerialGenerator..."

# Compilar con g++
if command -v g++ &> /dev/null; then
    g++ -o SerialGenerator SerialGenerator.cpp -std=c++11
    if [ $? -eq 0 ]; then
        echo "Compilación exitosa!"
        echo ""
        echo "Ejecutando generador..."
        ./SerialGenerator
    else
        echo "Error en la compilación"
        exit 1
    fi
elif command -v clang++ &> /dev/null; then
    clang++ -o SerialGenerator SerialGenerator.cpp -std=c++11
    if [ $? -eq 0 ]; then
        echo "Compilación exitosa!"
        echo ""
        echo "Ejecutando generador..."
        ./SerialGenerator
    else
        echo "Error en la compilación"
        exit 1
    fi
else
    echo "ERROR: No se encontró un compilador C++ compatible."
    echo ""
    echo "Por favor instala g++ o clang++"
    echo ""
    echo "O compila manualmente:"
    echo "  g++ -o SerialGenerator SerialGenerator.cpp -std=c++11"
    echo "  ./SerialGenerator"
    exit 1
fi

