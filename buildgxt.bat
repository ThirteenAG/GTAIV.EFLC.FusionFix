"tools\GXTCompiler\gxt.exe" -i "text/americanFF.txt" -o "data/update/common/text/americanFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/frenchFF.txt" -o "data/update/common/text/frenchFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/germanFF.txt" -o "data/update/common/text/germanFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/italianFF.txt" -o "data/update/common/text/italianFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/spanishFF.txt" -o "data/update/common/text/spanishFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/russianFF.txt" -o "data/update/common/text/russianFF.gxt" -t "tools/GXTCompiler/tables/iv_table_rus_pc.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
rem Japanese dialogue uses the high bit on ~z~. Keep the menu and control tags in their original encoding.
if not exist build mkdir build || exit /b 1
powershell -NoProfile -Command "$ErrorActionPreference = 'Stop'; $text = [IO.File]::ReadAllText('text/japaneseFF.txt'); $tag = -join ('~z~'.ToCharArray() | ForEach-Object { [char](0x8000 -bor [int]$_) }); [IO.File]::WriteAllText('build/japaneseFF.txt', $text.Replace('~z~', $tag), [Text.Encoding]::UTF8)" || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "build/japaneseFF.txt" -o "data/update/common/text/japaneseFF.gxt" -t "tools/GXTCompiler/tables/iv_table_jpn_pc.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1

set "labels=data\plugins\GTAIV.EFLC.FusionFix\CompleteEdition\Japanese\labels"
if not exist "%labels%" mkdir "%labels%" || exit /b 1

for %%L in (american french german italian spanish russian japanese) do call :labels %%L || exit /b 1

rem The episode font atlases extend the PC Japanese character table.
for %%E in (TLAD TBoGT) do (
    if not exist "data\update\%%E\common\text" mkdir "data\update\%%E\common\text" || exit /b 1
    copy /b /y "tools\GXTCompiler\tables\iv_table_jpn_pc.txt"+"tools\GXTCompiler\tables\iv_table_jpn_%%E.txt" "build\iv_table_jpn_%%E.txt" >nul || exit /b 1
    "tools\GXTCompiler\gxt.exe" -i "text/%%E/japanese.txt" -o "data/update/%%E/common/text/japanese.gxt" -t "build/iv_table_jpn_%%E.txt" -h1 -k JENKINS -w1 -m0 -d0 -~ || exit /b 1
)
exit /b 0

:labels
set "table=iv_table"
if "%1"=="japanese" set "table=iv_table_jpn_pc"
if "%1"=="russian" set "table=iv_table_rus_pc"
"tools\GXTCompiler\gxt.exe" -i "text/Japanese/%1.txt" -o "%labels%/%1.gxt" -t "tools/GXTCompiler/tables/%table%.txt" -h1 -k JENKINS -w1 -m0
exit /b %errorlevel%
