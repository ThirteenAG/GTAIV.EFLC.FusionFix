@echo off
setlocal
set "images=data\update\GTAIV.EFLC.FusionFix"
set "scripts=data\plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\scripts"
for %%D in ("%images%\IV" "%images%\TLAD" "%images%\TBoGT" "%scripts%") do if not exist "%%~D" mkdir "%%~D" || exit /b 1
pushd tools\IMGConsole || exit /b 1
fastman92ImgConsole32.exe -script "..\..\%images%\cdimagemake.ims"
set "result=%errorlevel%"
popd
if not "%result%"=="0" exit /b %result%

rem Only supplement the stock episode archive; a replacement archive belongs to the player.
call :hash IV GTAIV || exit /b 1
call :hash TLAD TLAD || exit /b 1
call :hash TBoGT TBOGT
exit /b %errorlevel%

:hash
if not exist "%scripts%\%1.Japanese.img" exit /b 1
powershell -NoProfile -Command "$ErrorActionPreference = 'Stop'; [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes('%images%\%1\%2.FusionFix.img'))).Replace('-','')" > "%scripts%\%1.Japanese.img.sha256"
exit /b %errorlevel%
