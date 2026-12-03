@echo off
setlocal
set "root=textures"
set "output=data\update"
call :build "" || exit /b 1
set "root=textures\Japanese"
set "output=data\plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese"
call :build ""
exit /b %errorlevel%

:build
for /d %%D in ("%root%\%~1*") do (
    if /i "%%~xD"==".wtd" (
        if not exist "%output%\%~1." mkdir "%output%\%~1." || exit /b 1
        rem fftdc accepts ANSI paths. Keep the repository path out of its arguments.
        tools\ResourceBuilder\fftdc.exe -c_wtd_v8 ".\%output%\%~1%%~nxD" -f ".\%%D" || exit /b 1
        if not exist "%output%\%~1%%~nxD" exit /b 1
    ) else if /i not "%%~nxD"=="Japanese" (
        call :build "%~1%%~nxD\" || exit /b 1
    )
)
exit /b 0
