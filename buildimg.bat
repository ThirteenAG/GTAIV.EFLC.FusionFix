@echo off
setlocal
set "images=data\update\GTAIV.EFLC.FusionFix"
set "scripts=data\plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\scripts"
for %%D in ("%images%\IV" "%images%\TLAD" "%images%\TBoGT" "%scripts%") do if not exist "%%~D" mkdir "%%~D" || exit /b 1
pushd tools\IMGConsole || exit /b 1
fastman92ImgConsole32.exe -script "..\..\%images%\cdimagemake.ims" || exit /b 1
popd

rem Only supplement the stock episode archive; a replacement archive belongs to the player.
for %%E in (IV TLAD TBoGT) do (
    if not exist "%scripts%\%%E.Japanese.img" exit /b 1
    for %%I in ("%images%\%%E\*.FusionFix.img") do (
        powershell -NoProfile -Command "[BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes('%%~I'))).Replace('-','')" > "%scripts%\%%E.Japanese.img.sha256" || exit /b 1
    )
)
exit /b 0
