@echo off
REM Script para compilar el generador de seriales en Windows
REM Requiere: MinGW, Visual Studio, o cualquier compilador C++11

echo Compilando SerialGenerator...

REM Intentar con g++ (MinGW)
where g++ >nul 2>&1
if %ERRORLEVEL% == 0 (
    echo Usando g++ (MinGW)...
    g++ -o SerialGenerator.exe SerialGenerator.cpp -std=c++11
    if %ERRORLEVEL% == 0 (
        echo Compilacion exitosa!
        echo.
        echo Ejecutando generador...
        SerialGenerator.exe
        goto :end
    )
)

REM Intentar con cl (Visual Studio)
where cl >nul 2>&1
if %ERRORLEVEL% == 0 (
    echo Usando cl (Visual Studio)...
    cl /EHsc /std:c++11 SerialGenerator.cpp /Fe:SerialGenerator.exe
    if %ERRORLEVEL% == 0 (
        echo Compilacion exitosa!
        echo.
        echo Ejecutando generador...
        SerialGenerator.exe
        goto :end
    )
)

echo ERROR: No se encontro un compilador C++ compatible.
echo.
echo Por favor instala uno de los siguientes:
echo - MinGW (g++)
echo - Visual Studio (cl)
echo.
echo O compila manualmente:
echo   g++ -o SerialGenerator.exe SerialGenerator.cpp -std=c++11
echo   SerialGenerator.exe

:end
pause

