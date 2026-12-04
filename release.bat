call tools\EmbedPDB\EmbedPDB.exe bin\GTAIV.EFLC.FusionFix.asi
call tools\EmbedPDB\EmbedPDB.exe bin\d3d9.dll

powershell -NoProfile -ExecutionPolicy Bypass -File "sign.ps1" -SearchPaths ".\bin\GTAIV.EFLC.FusionFix.asi .\bin\d3d9.dll"

if not exist data\plugins mkdir data\plugins
copy bin\GTAIV.EFLC.FusionFix.asi data\plugins\GTAIV.EFLC.FusionFix.asi || exit /b 1
rem d3d9.dll is only a pass-through to the system's d3d9.dll (source/d3d9)
copy bin\d3d9.dll data\d3d9.dll

call buildimg.bat || exit /b 1
call buildwtd.bat || exit /b 1
call buildshaders.bat
call buildgxt.bat || exit /b 1

rem Drop obsolete and excluded paths when updating an existing release.
7z a -up0q0 "GTAIV.EFLC.FusionFix.zip" ".\data\*" ^
-x!update\GTAIV.EFLC.FusionFix\GTAIV.EFLC.FusionFix ^
-x!update\GTAIV.EFLC.FusionFix\GTAIV.FusionFix ^
-x!update\GTAIV.EFLC.FusionFix\TLAD.FusionFix ^
-x!update\GTAIV.EFLC.FusionFix\TBOGT.FusionFix ^
-x!plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\labels ^
-x!plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\common\text\japanese.gxt ^
-x!plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\scripts\IV.Japanese.img* ^
-x!update\GTAIV.EFLC.FusionFix\TLAD.Japanese ^
-x!update\GTAIV.EFLC.FusionFix\TBOGT.Japanese ^
-x!update\GTAIV.EFLC.FusionFix\FusionTrees ^
-x!update\GTAIV.EFLC.FusionFix\FusionLights ^
-x!update\GTAIV.EFLC.FusionFix\cdimagemake.ims ^
-x!update\GTAIV.EFLC.FusionFix\TLAD\TLAD.Japanese.img ^
-x!update\common\text\japanese.gxt ^
-x!plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\TLAD\common\text\japanese.gxt ^
-x!plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\TBoGT\common\text\japanese.gxt ^
-x!plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\TLAD\pc\textures\fonts_j.wtd ^
-x!plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\TBoGT\pc\textures\fonts_j.wtd ^
-x!FusionFixHub.exe ^
-xr!*\.gitkeep

exit /b %errorlevel%
