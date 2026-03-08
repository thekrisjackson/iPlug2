@echo off
setlocal EnableExtensions EnableDelayedExpansion
chcp 65001>nul

rem =========================
rem === Parámetros (opc.) ===
rem =========================
if not defined CLONE_DIR set "CLONE_DIR=C:\dev\iPlug2"
if not defined EXAMPLE   set "EXAMPLE=IPlugEffect"
if not defined CONFIG    set "CONFIG=Debug"
if not defined PLATFORM  set "PLATFORM=x64"
if not defined GIT_URL   set "GIT_URL=https://github.com/iPlug2/iPlug2.git"

echo [INFO] CLONE_DIR=%CLONE_DIR%
echo [INFO] EXAMPLE=%EXAMPLE%   CONFIG=%CONFIG%   PLATFORM=%PLATFORM%

rem =========================
rem === Dependencias base ===
rem =========================
where git >NUL 2>&1 || (echo [ERROR] Git no esta en PATH. Instala Git for Windows. & exit /b 1)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "MSBUILD="

if exist "%VSWHERE%" (
  for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -property installationPath`) do set "VSINSTALL=%%I"
  if defined VSINSTALL set "MSBUILD=%VSINSTALL%\MSBuild\Current\Bin\MSBuild.exe"
)
if not defined MSBUILD (
  for /f "usebackq delims=" %%I in (`where msbuild 2^>NUL`) do set "MSBUILD=%%~fI"
)
if not exist "%MSBUILD%" (
  echo [ERROR] No encuentro MSBuild. Instala Visual Studio (MSBuild + Desktop C++).
  exit /b 1
)

rem =========================
rem === Clonar iPlug2 =======
rem =========================
if exist "%CLONE_DIR%\.git" (
  echo [STEP] Ya existe repo en %CLONE_DIR%. Actualizando...
  pushd "%CLONE_DIR%" || (echo [ERROR] No puedo entrar en %CLONE_DIR% & exit /b 1)
  git fetch --all || (echo [WARN] fetch fallo.)
  git pull --ff-only || (echo [WARN] pull fallo.)
) else (
  echo [STEP] Clonando iPlug2 en %CLONE_DIR% ...
  git clone --recursive "%GIT_URL%" "%CLONE_DIR%" || (echo [ERROR] git clone fallo. & exit /b 1)
  pushd "%CLONE_DIR%" || (echo [ERROR] No puedo entrar en %CLONE_DIR% & exit /b 1)
)

echo [STEP] Submodulos (WDL/IGraphics/etc.)...
git submodule update --init --recursive || (echo [ERROR] submodules fallo. & exit /b 1)

rem ===============================
rem === Descargar SDKs (VST3)  ====
rem ===============================
set "DEP_IPLUG=%CD%\Dependencies\IPlug"
set "VST3_SDK_DIR=%DEP_IPLUG%\VST3_SDK"
if not exist "%DEP_IPLUG%" mkdir "%DEP_IPLUG%" >NUL 2>&1

set "DL_BAT=%DEP_IPLUG%\download-iplug-sdks.bat"
set "DL_PS1=%DEP_IPLUG%\download-iplug-sdks.ps1"

echo [STEP] Descargando VST3 SDK con scripts de iPlug2...
if exist "%DL_BAT%" (
  call "%DL_BAT%" || (echo [WARN] 'download-iplug-sdks.bat' fallo. Intento PowerShell...)
) else if exist "%DL_PS1%" (
  powershell -ExecutionPolicy Bypass -File "%DL_PS1%" || (echo [WARN] 'download-iplug-sdks.ps1' fallo.)
) else (
  echo [WARN] No encuentro scripts de descarga; continuo si ya tienes el SDK.
)

if not exist "%VST3_SDK_DIR%\pluginterfaces\base\funknown.h" (
  echo [ERROR] Falta el VST3 SDK en: %VST3_SDK_DIR%
  echo         Debe contener "pluginterfaces", "base", "public.sdk".
  echo         Colocalo ahi y relanza este .bat.
  exit /b 1
)

rem ==========================================
rem === Property sheet con rutas/defines  ====
rem ==========================================
set "EX_DIR=%CD%\Examples\%EXAMPLE%"
set "PROJ_DIR=%EX_DIR%\projects"
set "CFG_DIR=%PROJ_DIR%\config"
set "PROPS=%CFG_DIR%\%EXAMPLE%-win.props"
set "VCPROJ=%PROJ_DIR%\%EXAMPLE%-vst3.vcxproj"
set "SLN=%PROJ_DIR%\%EXAMPLE%.sln"

if not exist "%EX_DIR%" (
  echo [ERROR] No existe el ejemplo: %EX_DIR%
  exit /b 1
)
if not exist "%CFG_DIR%" mkdir "%CFG_DIR%" >NUL 2>&1

echo [STEP] Escribiendo %PROPS%
(
  echo ^<?xml version="1.0" encoding="utf-8"?^>
  echo ^<Project ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003"^>
  echo   ^<PropertyGroup Label="UserMacros"^>
  echo     ^<IPLUG2_ROOT^>%CD%^</IPLUG2_ROOT^>
  echo     ^<WDL_PATH^>$(IPLUG2_ROOT)\WDL^</WDL_PATH^>
  echo     ^<VST3_SDK^>%VST3_SDK_DIR%^</VST3_SDK^>
  echo     ^<APP_RESOURCES_DIR^>$(MSBuildThisFileDirectory)..\..\resources^</APP_RESOURCES_DIR^>
  echo   ^</PropertyGroup^>
  echo   ^<ItemDefinitionGroup^>
  echo     ^<ClCompile^>
  echo       ^<AdditionalIncludeDirectories^>$(IPLUG2_ROOT);$(IPLUG2_ROOT)\IPlug;$(IPLUG2_ROOT)\IGraphics;$(IPLUG2_ROOT)\IGraphics\Controls;$(IPLUG2_ROOT)\IGraphics\Extras;$(WDL_PATH);$(VST3_SDK);%%(AdditionalIncludeDirectories)^</AdditionalIncludeDirectories^>
  echo       ^<PreprocessorDefinitions^>IGRAPHICS_NANOVG;IGRAPHICS_GL2;WIN32;_WINDOWS;NOMINMAX;%%(PreprocessorDefinitions)^</PreprocessorDefinitions^>
  echo       ^<LanguageStandard^>stdcpp17^</LanguageStandard^>
  echo       ^<MultiProcessorCompilation^>true^</MultiProcessorCompilation^>
  echo     ^</ClCompile^>
  echo     ^<Link^>
  echo       ^<AdditionalDependencies^>opengl32.lib;%%(AdditionalDependencies)^</AdditionalDependencies^>
  echo       ^<OutputFile^>$(OutDir)$(TargetName)$(TargetExt)^</OutputFile^>
  echo     ^</Link^>
  echo   ^</ItemDefinitionGroup^>
  echo   ^<PropertyGroup^>
  echo     ^<OutDir^>$(SolutionDir)build\$(Platform)\$(Configuration)\^</OutDir^>
  echo     ^<IntDir^>$(SolutionDir)build\intermediate\$(ProjectName)\$(Platform)\$(Configuration)\^</IntDir^>
  echo   ^</PropertyGroup^>
  echo ^</Project^>
) > "%PROPS%"

if not exist "%VCPROJ%" (
  echo [ERROR] No encuentro el proyecto: %VCPROJ%
  exit /b 1
)

rem Aseguramos que el .vcxproj importa el props via ruta robusta
findstr /C:"config\%EXAMPLE%-win.props" "%VCPROJ%" >NUL 2>&1
if errorlevel 1 (
  echo [STEP] Añadiendo import del props al .vcxproj...
  copy /Y "%VCPROJ%" "%VCPROJ%.bak" >NUL
  > "%VCPROJ%" (
    for /f "usebackq delims=" %%L in ("%VCPROJ%.bak") do (
      set "L=%%L"
      echo(!L!
      rem (no insertamos automaticamente para evitar romper el XML)
    )
  )
  echo [WARN] Si algo falla, abre "%VCPROJ%" y añade:
  echo   ^<Import Project="$(MSBuildThisFileDirectory)config\%EXAMPLE%-win.props" /^>
)

if not exist "%SLN%" (
  echo [ERROR] No encuentro la solucion: %SLN%
  exit /b 1
)

rem =========================
rem === Compilar la .sln ====
rem =========================
echo [STEP] Compilando: %SLN%  (%CONFIG%|%PLATFORM%)
"%MSBUILD%" "%SLN%" /m /restore /p:Configuration=%CONFIG% /p:Platform=%PLATFORM%
set "EC=%ERRORLEVEL%"

if not "%EC%"=="0" (
  echo [FAIL] Compilacion con errores. Codigo: %EC%
  exit /b %EC%
)

echo [OK] Compilado sin errores.
popd
exit /b 0
