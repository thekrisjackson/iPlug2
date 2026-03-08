param(
  [string]$CloneDir = "C:\dev\iPlug2",
  [string]$Example  = "IPlugEffect",
  [ValidateSet("Debug","Release")][string]$Config = "Debug",
  [ValidateSet("x64","Win32")][string]$Platform = "x64",
  [ValidateSet("2022","2019")][string]$VS = "2022",
  [string]$GitUrl  = "https://github.com/iPlug2/iPlug2.git"
)

$ErrorActionPreference = "Stop"

function Get-MSBuild {
  $vswhere = "$Env:ProgramFiles(x86)\Microsoft Visual Studio\Installer\vswhere.exe"
  if (Test-Path $vswhere) {
    $root = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
    if ($root) {
      $msbuild = Join-Path $root "MSBuild\Current\Bin\MSBuild.exe"
      if (Test-Path $msbuild) { return $msbuild }
    }
  }
  $alt = (Get-Command msbuild.exe -ErrorAction SilentlyContinue).Source
  if ($alt) { return $alt }
  throw "No se encontró MSBuild. Instala Visual Studio con MSBuild + Desktop C++."
}

function Run([string]$cmd, [string]$wd = $PWD) {
  Write-Host "[RUN] $cmd" -ForegroundColor Cyan
  & cmd.exe /c $cmd | Write-Host
  if ($LASTEXITCODE -ne 0) { throw "Falló: $cmd" }
}

# 1) Clonar/actualizar iPlug2
if (Test-Path (Join-Path $CloneDir ".git")) {
  Write-Host "[STEP] Repo ya existe: $CloneDir → pull" -ForegroundColor Yellow
  Set-Location $CloneDir
  Run "git fetch --all"
  Run "git pull --ff-only"
} else {
  Write-Host "[STEP] Clonando iPlug2 en $CloneDir" -ForegroundColor Green
  Run "git clone --recursive `"$GitUrl`" `"$CloneDir`""
  Set-Location $CloneDir
}

# 2) Submódulos (WDL/IGraphics/etc.)
Write-Host "[STEP] Submódulos" -ForegroundColor Green
Run "git submodule update --init --recursive"

# 3) Descargar SDKs (VST3) usando los scripts oficiales
$depIPlug = Join-Path $PWD "Dependencies\IPlug"
$vst3SDK  = Join-Path $depIPlug "VST3_SDK"
New-Item -ItemType Directory -Force -Path $depIPlug | Out-Null

$bat = Join-Path $depIPlug "download-iplug-sdks.bat"
$ps1 = Join-Path $depIPlug "download-iplug-sdks.ps1"

Write-Host "[STEP] Descargando VST3 SDK..." -ForegroundColor Green
if (Test-Path $bat) {
  Run "`"$bat`""
} elseif (Test-Path $ps1) {
  Write-Host "[RUN] PowerShell download-iplug-sdks.ps1" -ForegroundColor Cyan
  powershell -ExecutionPolicy Bypass -File $ps1
  if ($LASTEXITCODE -ne 0) { throw "Falló download-iplug-sdks.ps1" }
} else {
  Write-Host "[WARN] No encuentro scripts de descarga; continúo si el SDK ya está." -ForegroundColor Yellow
}

# Validar SDK
$funknown = Join-Path $vst3SDK "pluginterfaces\base\funknown.h"
if (!(Test-Path $funknown)) {
  throw "Falta VST3 SDK en $vst3SDK (pluginterfaces/base/funknown.h no existe). Colócalo y relanza."
}

# 4) Generar soluciones/ proyectos con el generador oficial
$gen = Join-Path $PWD ("scripts\win\generate_vs{0}.bat" -f $VS)
if (!(Test-Path $gen)) {
  throw "No existe $gen. Revisa la carpeta scripts\win del repo."
}
Write-Host "[STEP] Generando soluciones VS$VS" -ForegroundColor Green
Run "`"$gen`""

# 5) Compilar la solución del ejemplo
$projDir = Join-Path $PWD ("Examples\{0}\projects" -f $Example)
$sln     = Join-Path $projDir ("{0}.sln" -f $Example)
if (!(Test-Path $sln)) { throw "No existe la solución: $sln" }

$msbuild = Get-MSBuild
Write-Host "[STEP] Compilando $Example.sln ($Config|$Platform) con $msbuild" -ForegroundColor Green
& "$msbuild" "$sln" /m /restore /p:Configuration=$Config /p:Platform=$Platform
if ($LASTEXITCODE -ne 0) { throw "Compilación fallida ($LASTEXITCODE)" }

Write-Host "[OK] ¡Compilado sin errores!" -ForegroundColor Green
