@echo off
setlocal
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "PLANTFADE_VS=%%i"
if not defined PLANTFADE_VS exit /b 1
call "%PLANTFADE_VS%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1
pushd "%~dp0.."
if not exist build mkdir build
cl /nologo /std:c++20 /EHsc /W4 /WX /Od /Fe:build\plantfade-test.exe /Fo:build\plantfade-test.obj tests\plantfade.cpp
if errorlevel 1 exit /b 1
build\plantfade-test.exe
if errorlevel 1 exit /b 1
popd
endlocal
