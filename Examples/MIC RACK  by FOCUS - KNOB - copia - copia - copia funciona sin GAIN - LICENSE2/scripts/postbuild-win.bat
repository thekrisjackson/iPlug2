@echo off

REM - CALL "$(SolutionDir)scripts\postbuild-win.bat" "$(TargetExt)" "$(BINARY_NAME)" "$(Platform)" "$(COPY_VST2)" "$(TargetPath)" "$(VST2_32_PATH)" "$(VST2_64_PATH)" "$(VST3_32_PATH)" "$(VST3_64_PATH)" "$(AAX_32_PATH)" "$(AAX_64_PATH)" "$(CLAP_PATH)" "$(BUILD_DIR)" "$(VST_ICON)" "$(AAX_ICON)" "$(CREATE_BUNDLE_SCRIPT)" "$(ICUDAT_PATH)"

set "FORMAT=%~1"
set "NAME=%~2"
set "PLATFORM=%~3"
set "COPY_VST2=%~4"
set "BUILT_BINARY=%~5"
set "VST2_32_PATH=%~6"
set "VST2_64_PATH=%~7"
set "VST3_32_PATH=%~8"
set "VST3_64_PATH=%~9"
shift
shift 
shift
shift
shift 
shift
shift
set "AAX_32_PATH=%~3"
set "AAX_64_PATH=%~4"
set "CLAP_PATH=%~5"
set "BUILD_DIR=%~6"
set "VST_ICON=%~7"
set "AAX_ICON=%~8"
set "CREATE_BUNDLE_SCRIPT=%~9"
shift
set "ICUDAT_PATH=%~9"

echo POSTBUILD SCRIPT VARIABLES -----------------------------------------------------
echo FORMAT %FORMAT% 
echo NAME %NAME% 
echo PLATFORM %PLATFORM% 
echo COPY_VST2 %COPY_VST2% 
echo BUILT_BINARY %BUILT_BINARY% 
echo VST2_32_PATH %VST2_32_PATH% 
echo VST2_64_PATH %VST2_64_PATH% 
echo VST3_32_PATH %VST3_32_PATH% 
echo VST3_64_PATH %VST3_64_PATH% 
echo CLAP_PATH %CLAP_PATH% 
echo BUILD_DIR %BUILD_DIR%
echo VST_ICON %VST_ICON% 
echo AAX_ICON %AAX_ICON% 
echo CREATE_BUNDLE_SCRIPT %CREATE_BUNDLE_SCRIPT%
echo ICUDAT_PATH %ICUDAT_PATH%
echo END POSTBUILD SCRIPT VARIABLES -----------------------------------------------------

exit /b 0

if "%PLATFORM%" == "Win32" (
  if exist "%ICUDAT_PATH%" (
    echo copying icudtl.dat file next to built binary: %BUILT_BINARY%
    for %%F in ("%BUILT_BINARY%") do (
      copy /y "%ICUDAT_PATH%" "%%~dpF" >nul 2>&1
    )
  ) else (
    echo icudtl.dat not found at %ICUDAT_PATH%, skipping...
  )

  if "%FORMAT%" == ".exe" (
    echo copying exe to build dir: %BUILD_DIR%\%NAME%_%PLATFORM%.exe
    copy /y "%BUILT_BINARY%" "%BUILD_DIR%\%NAME%_%PLATFORM%.exe" >nul 2>&1
    if exist "%ICUDAT_PATH%" (
      echo copying dat file to build dir: %BUILD_DIR%
      copy /y "%ICUDAT_PATH%" "%BUILD_DIR%" >nul 2>&1
    )
  )

  if "%FORMAT%" == ".dll" (
    copy /y "%BUILT_BINARY%" "%BUILD_DIR%\%NAME%_%PLATFORM%.dll" >nul 2>&1
    if exist "%ICUDAT_PATH%" (
      copy /y "%ICUDAT_PATH%" "%BUILD_DIR%" >nul 2>&1
    )
  )
  
  if "%FORMAT%" == ".dll" (
    if "%COPY_VST2%" == "1" (
      echo copying 32bit binary to 32bit VST2 Plugins folder ... 
      copy /y "%BUILT_BINARY%" "%VST2_32_PATH%" >nul 2>&1
      if exist "%ICUDAT_PATH%" (
        copy /y "%ICUDAT_PATH%" "%VST2_32_PATH%" >nul 2>&1
      )
    ) else (
      echo not copying 32bit VST2 binary
    )
  )
  
  if "%FORMAT%" == ".vst3" (
    echo copying 32bit binary to VST3 BUNDLE ..
    call "%CREATE_BUNDLE_SCRIPT%" "%BUILD_DIR%\%NAME%.vst3" "%VST_ICON%" "%FORMAT%"
    copy /y "%BUILT_BINARY%" "%BUILD_DIR%\%NAME%.vst3\Contents\x86-win" >nul 2>&1
    if exist "%ICUDAT_PATH%" (
      copy /y "%ICUDAT_PATH%" "%BUILD_DIR%\%NAME%.vst3\Contents\x86-win" >nul 2>&1
    )
    REM Copy to local vst3 folder (no admin rights needed)
    set "LOCAL_VST3_PATH=%~dp0..\vst3"
    if not exist "%LOCAL_VST3_PATH%" (
      mkdir "%LOCAL_VST3_PATH%"
    )
    echo copying VST3 bundle to local vst3 folder: %LOCAL_VST3_PATH%
    call "%CREATE_BUNDLE_SCRIPT%" "%LOCAL_VST3_PATH%\%NAME%.vst3" "%VST_ICON%" "%FORMAT%"
    xcopy /E /H /Y /I "%BUILD_DIR%\%NAME%.vst3\Contents\*" "%LOCAL_VST3_PATH%\%NAME%.vst3\Contents\" >nul 2>&1
    
    REM Copy to C:\Program Files\Common Files\VST3 (requires admin rights)
    set "SYSTEM_VST3_PATH=C:\Program Files\Common Files\VST3"
    if exist "%SYSTEM_VST3_PATH%" (
      echo copying VST3 bundle to system VST3 folder: %SYSTEM_VST3_PATH%
      call "%CREATE_BUNDLE_SCRIPT%" "%SYSTEM_VST3_PATH%\%NAME%.vst3" "%VST_ICON%" "%FORMAT%" 2>nul
      if not errorlevel 1 (
        xcopy /E /H /Y "%BUILD_DIR%\%NAME%.vst3\Contents\*" "%SYSTEM_VST3_PATH%\%NAME%.vst3\Contents\" 2>nul
        if errorlevel 1 (
          echo Warning: Could not copy to system VST3 folder. Run Visual Studio as Administrator or copy manually.
        ) else (
          echo Successfully copied to system VST3 folder.
        )
      )
    ) else (
      echo System VST3 folder does not exist: %SYSTEM_VST3_PATH%
    )
    
    REM Copy to configured VST3 path
    if exist "%VST3_32_PATH%" ( 
      echo copying VST3 bundle to configured VST3 folder: %VST3_32_PATH%
      call "%CREATE_BUNDLE_SCRIPT%" "%VST3_32_PATH%\%NAME%.vst3" "%VST_ICON%" "%FORMAT%" >nul 2>&1
      xcopy /E /H /Y "%BUILD_DIR%\%NAME%.vst3\Contents\*"  "%VST3_32_PATH%\%NAME%.vst3\Contents\" >nul 2>&1
    )
  )
  
  if "%FORMAT%" == ".aaxplugin" (
    echo copying 32bit binary to AAX BUNDLE ..
    call "%CREATE_BUNDLE_SCRIPT%" "%BUILD_DIR%\%NAME%.aaxplugin" "%AAX_ICON%" "%FORMAT%"
    copy /y "%BUILT_BINARY%" "%BUILD_DIR%\%NAME%.aaxplugin\Contents\Win32" >nul 2>&1
    if exist "%ICUDAT_PATH%" (
      copy /y "%ICUDAT_PATH%" "%BUILD_DIR%\%NAME%.aaxplugin\Contents\Win32" >nul 2>&1
    )
    echo copying 32bit bundle to 32bit AAX Plugins folder ... 
    call "%CREATE_BUNDLE_SCRIPT%" "%BUILD_DIR%\%NAME%.aaxplugin" "%AAX_ICON%" "%FORMAT%"
    xcopy /E /H /Y "%BUILD_DIR%\%NAME%.aaxplugin\Contents\*" "%AAX_32_PATH%\%NAME%.aaxplugin\Contents\" >nul 2>&1
  )
)

if "%PLATFORM%" == "x64" (
  
  if exist "%ICUDAT_PATH%" (
    echo copying icudtl.dat file next to built binary: %BUILT_BINARY%
    for %%F in ("%BUILT_BINARY%") do (
      copy /y "%ICUDAT_PATH%" "%%~dpF" >nul 2>&1
    )
  ) else (
    echo icudtl.dat not found at %ICUDAT_PATH%, skipping...
  )

  if not exist "%ProgramFiles(x86)%" (
    echo "This batch script fails on 32 bit windows... edit accordingly"
  )

  if "%FORMAT%" == ".exe" (
    echo copying exe to build dir: %BUILD_DIR%\%NAME%_%PLATFORM%.exe
    copy /y "%BUILT_BINARY%" "%BUILD_DIR%\%NAME%_%PLATFORM%.exe" >nul 2>&1
    if exist "%ICUDAT_PATH%" (
      echo copying dat file to build dir: %BUILD_DIR%
      copy /y "%ICUDAT_PATH%" "%BUILD_DIR%" >nul 2>&1
    )
  )

  if "%FORMAT%" == ".dll" (
    copy /y "%BUILT_BINARY%" "%BUILD_DIR%\%NAME%_%PLATFORM%.dll" >nul 2>&1
    if exist "%ICUDAT_PATH%" (
      copy /y "%ICUDAT_PATH%" "%BUILD_DIR%" >nul 2>&1
    )
  )
  
  if "%FORMAT%" == ".dll" (
    if "%COPY_VST2%" == "1" (
      echo copying 64bit binary to 64bit VST2 Plugins folder ... 
      copy /y "%BUILT_BINARY%" "%VST2_64_PATH%" >nul 2>&1
      if exist "%ICUDAT_PATH%" (
        copy /y "%ICUDAT_PATH%" "%VST2_64_PATH%" >nul 2>&1
      )
    ) else (
      echo not copying 64bit VST2 binary
    )
  )
  
  if "%FORMAT%" == ".vst3" (
    echo copying 64bit binary to VST3 BUNDLE ...
    call "%CREATE_BUNDLE_SCRIPT%" "%BUILD_DIR%\%NAME%.vst3" "%VST_ICON%" "%FORMAT%"
    copy /y "%BUILT_BINARY%" "%BUILD_DIR%\%NAME%.vst3\Contents\x86_64-win" >nul 2>&1
    if exist "%ICUDAT_PATH%" (
      copy /y "%ICUDAT_PATH%" "%BUILD_DIR%\%NAME%.vst3\Contents\x86_64-win" >nul 2>&1
    )
    REM Copy to local vst3 folder (no admin rights needed)
    set "LOCAL_VST3_PATH=%~dp0..\vst3"
    if not exist "%LOCAL_VST3_PATH%" (
      mkdir "%LOCAL_VST3_PATH%"
    )
    echo copying VST3 bundle to local vst3 folder: %LOCAL_VST3_PATH%
    call "%CREATE_BUNDLE_SCRIPT%" "%LOCAL_VST3_PATH%\%NAME%.vst3" "%VST_ICON%" "%FORMAT%"
    xcopy /E /H /Y /I "%BUILD_DIR%\%NAME%.vst3\Contents\*" "%LOCAL_VST3_PATH%\%NAME%.vst3\Contents\" >nul 2>&1
    
    REM Copy to C:\Program Files\Common Files\VST3 (requires admin rights)
    set "SYSTEM_VST3_PATH=C:\Program Files\Common Files\VST3"
    if exist "%SYSTEM_VST3_PATH%" (
      echo copying VST3 bundle to system VST3 folder: %SYSTEM_VST3_PATH%
      call "%CREATE_BUNDLE_SCRIPT%" "%SYSTEM_VST3_PATH%\%NAME%.vst3" "%VST_ICON%" "%FORMAT%" 2>nul
      if not errorlevel 1 (
        xcopy /E /H /Y "%BUILD_DIR%\%NAME%.vst3\Contents\*" "%SYSTEM_VST3_PATH%\%NAME%.vst3\Contents\" 2>nul
        if errorlevel 1 (
          echo Warning: Could not copy to system VST3 folder. Run Visual Studio as Administrator or copy manually.
        ) else (
          echo Successfully copied to system VST3 folder.
        )
      )
    ) else (
      echo System VST3 folder does not exist: %SYSTEM_VST3_PATH%
    )
    
    REM Copy to configured VST3 path
    if exist "%VST3_64_PATH%" (
      echo copying VST3 bundle to configured VST3 folder: %VST3_64_PATH%
      call "%CREATE_BUNDLE_SCRIPT%" "%VST3_64_PATH%\%NAME%.vst3" "%VST_ICON%" "%FORMAT%" >nul 2>&1
      xcopy /E /H /Y "%BUILD_DIR%\%NAME%.vst3\Contents\*"  "%VST3_64_PATH%\%NAME%.vst3\Contents\" >nul 2>&1
    )
  )
  
  if "%FORMAT%" == ".aaxplugin" (
    echo copying 64bit binary to AAX BUNDLE ...
    call "%CREATE_BUNDLE_SCRIPT%" "%BUILD_DIR%\%NAME%.aaxplugin" "%AAX_ICON%" "%FORMAT%"
    copy /y "%BUILT_BINARY%" "%BUILD_DIR%\%NAME%.aaxplugin\Contents\x64" >nul 2>&1
    if exist "%ICUDAT_PATH%" (
      copy /y "%ICUDAT_PATH%" "%BUILD_DIR%\%NAME%.aaxplugin\Contents\x64" >nul 2>&1
    )
    echo copying 64bit bundle to 64bit AAX Plugins folder ... 
    call "%CREATE_BUNDLE_SCRIPT%" "%BUILD_DIR%\%NAME%.aaxplugin" "%AAX_ICON%" "%FORMAT%"
    xcopy /E /H /Y "%BUILD_DIR%\%NAME%.aaxplugin\Contents\*" "%AAX_64_PATH%\%NAME%.aaxplugin\Contents\" >nul 2>&1
  )
  
  if "%FORMAT%" == ".clap" (
    echo copying binary to CLAP Plugins folder ... 
    copy /y "%BUILT_BINARY%" "%CLAP_PATH%" >nul 2>&1
    if exist "%ICUDAT_PATH%" (
      copy /y "%ICUDAT_PATH%" "%CLAP_PATH%" >nul 2>&1
    )
  )
)

exit /b 0