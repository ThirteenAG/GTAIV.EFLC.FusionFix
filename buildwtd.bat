@echo off
setlocal
call :build ""
exit /b %errorlevel%

:build
for /d %%D in ("textures\%~1*") do (
    if /i "%%~xD"==".wtd" (
        if not exist "data\update\%~1." mkdir "data\update\%~1." || exit /b 1
        rem fftdc accepts ANSI paths. Keep the repository path out of its arguments.
        tools\ResourceBuilder\fftdc.exe -c_wtd_v8 ".\data\update\%~1%%~nxD" -f ".\%%D" || exit /b 1
        if not exist "data\update\%~1%%~nxD" exit /b 1
    ) else (
        call :build "%~1%%~nxD\" || exit /b 1
    )
)
exit /b 0
