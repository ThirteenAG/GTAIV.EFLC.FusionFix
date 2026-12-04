@echo off
setlocal
set "images=data\update\GTAIV.EFLC.FusionFix"
for %%D in ("%images%\IV" "%images%\TLAD" "%images%\TBoGT") do if not exist "%%~D" mkdir "%%~D" || exit /b 1
pushd tools\IMGConsole || exit /b 1
fastman92ImgConsole32.exe -script "..\..\%images%\cdimagemake.ims"
set "result=%errorlevel%"
popd
exit /b %result%
