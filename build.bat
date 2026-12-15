@echo off
rem build.bat test | mod | zip
setlocal
cd /d "%~dp0"
if "%~1"=="" (echo usage: build.bat test ^| mod ^| zip & exit /b 2)
set "VSW=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSW%" -latest -products * -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual Studio with C++ was not found & exit /b 1)
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build mkdir build
set "CF=/nologo /O2 /MT /EHa /std:c++20 /DNDEBUG /W3 /Isdk /Isrc /Fobuild\"
goto %~1

:test
cl %CF% tests\tests.cpp /Fe:build\tests.exe || exit /b 1
build\tests.exe
exit /b %errorlevel%

:mod
if not exist build\directional_ranges mkdir build\directional_ranges
cl %CF% src\directional_ranges.cpp /LD /Fe:build\directional_ranges.dll /link user32.lib || exit /b 1
copy /y build\directional_ranges.dll build\directional_ranges\ >nul
copy /y mod\mod.toml build\directional_ranges\ >nul
copy /y mod\README.md build\directional_ranges\ >nul
copy /y /b LICENSE+mod\license-gap.txt+sdk\LICENSE build\directional_ranges\LICENSE.txt >nul
exit /b 0

:zip
call "%~f0" test || exit /b 1
call "%~f0" mod || exit /b 1
if exist dist rmdir /s /q dist
mkdir dist\mods\directional_ranges
copy /y build\directional_ranges\*.* dist\mods\directional_ranges\ >nul || exit /b 1
"%SystemRoot%\System32\tar.exe" -a -c -f "dist\Directional Ranges 1.1.0.zip" -C dist mods || exit /b 1
rmdir /s /q dist\mods
exit /b 0
