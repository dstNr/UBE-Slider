@echo off
REM Configure, build and test UBE Slider (UBESlider). Keep this file pure ASCII.
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b 1
set "VS_CMAKE=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%VS_CMAKE%\CMake\bin;%VS_CMAKE%\Ninja;%PATH%"
if not defined VCPKG_ROOT set "VCPKG_ROOT=%USERPROFILE%\vcpkg"

cmake -S "%~dp0." -B "%~dp0build" -G Ninja ^
  -DCMAKE_BUILD_TYPE=RelWithDebInfo ^
  -DVCPKG_TARGET_TRIPLET=x64-windows-static-md ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake"
if errorlevel 1 exit /b 1
cmake --build "%~dp0build"
if errorlevel 1 exit /b 1
ctest --test-dir "%~dp0build" --output-on-failure
if errorlevel 1 exit /b 1
REM Local settings: the untracked build.local.bat may set UBECOMP_DEPLOY, PAPYRUS_COMPILER, PAPYRUS_IMPORTS.
if exist "%~dp0build.local.bat" call "%~dp0build.local.bat"

REM ESP and Papyrus. Without PAPYRUS_COMPILER only the ESP is built.
python "%~dp0tools\make_esp.py" "%~dp0build\UBESlider.esp"
if errorlevel 1 exit /b 1
REM No stale scripts: a skipped or failed compile must not leave old .pex files for the deploy.
del /Q "%~dp0build\scripts\*.pex" 2>nul
if not defined PAPYRUS_COMPILER (
  echo papyrus skipped: PAPYRUS_COMPILER not set
  goto :papyrus_done
)
"%PAPYRUS_COMPILER%" "%~dp0papyrus" -all -q -f="TESV_Papyrus_Flags.flg" -i="%PAPYRUS_IMPORTS%" -o="%~dp0build\scripts"
if errorlevel 1 (
  echo PAPYRUS_FAILED
  exit /b 1
)
:papyrus_done

REM Deploy target: a MO2 mod folder, set in build.local.bat, e.g.
REM   set "UBECOMP_DEPLOY=<MO2 instance>\mods\UBESlider"
REM Without it, build and test only (worktrees, CI).
if not defined UBECOMP_DEPLOY (
  echo deploy skipped: UBECOMP_DEPLOY not set
  goto :done
)

REM A running Skyrim holds the DLL open; a silent copy failure would test stale code.
tasklist /FI "IMAGENAME eq SkyrimSE.exe" 2>nul | find /I "SkyrimSE.exe" >nul
if not errorlevel 1 goto :game_running

set "PLUGINS=%UBECOMP_DEPLOY%\SKSE\Plugins"
if not exist "%PLUGINS%" mkdir "%PLUGINS%"
copy /Y "%~dp0build\UBESlider.dll" "%PLUGINS%\" >nul
if errorlevel 1 goto :copy_failed
REM The .pdb is deployed locally for crash logs, never packaged.
copy /Y "%~dp0build\UBESlider.pdb" "%PLUGINS%\" >nul
if errorlevel 1 goto :copy_failed
REM Seed the ini once; the tester edits the deployed copy.
if not exist "%PLUGINS%\UBESlider.ini" copy "%~dp0data\SKSE\Plugins\UBESlider.ini" "%PLUGINS%\" >nul
copy /Y "%~dp0build\UBESlider.esp" "%UBECOMP_DEPLOY%\" >nul
if errorlevel 1 goto :copy_failed
set "RACES=%UBECOMP_DEPLOY%\meshes\actors\character\facegenmorphs\UBESlider.esp"
if not exist "%RACES%" mkdir "%RACES%"
copy /Y "%~dp0data\meshes\actors\character\facegenmorphs\UBESlider.esp\races.ini" "%RACES%\" >nul
if errorlevel 1 goto :copy_failed
if exist "%~dp0build\scripts\*.pex" (
  if not exist "%UBECOMP_DEPLOY%\Scripts\Source" mkdir "%UBECOMP_DEPLOY%\Scripts\Source"
  copy /Y "%~dp0build\scripts\*.pex" "%UBECOMP_DEPLOY%\Scripts\" >nul
  if errorlevel 1 goto :copy_failed
  copy /Y "%~dp0papyrus\*.psc" "%UBECOMP_DEPLOY%\Scripts\Source\" >nul
  if errorlevel 1 goto :copy_failed
)
echo Deployed UBESlider.dll -^> %UBECOMP_DEPLOY%

:done
echo BUILD_OK
exit /b 0

:game_running
echo DEPLOY_FAILED: Skyrim is running and holding UBESlider.dll open. Close the game, then build again.
exit /b 1

:copy_failed
echo DEPLOY_FAILED: could not copy into %UBECOMP_DEPLOY%
exit /b 1