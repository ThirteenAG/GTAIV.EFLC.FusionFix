for %%L in (american french german italian spanish) do (
    "tools\GXTCompiler\gxt.exe" -i "text/%%LFF.txt" -o "data/update/common/text/%%LFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
)
"tools\GXTCompiler\gxt.exe" -i "text/russianFF.txt" -o "data/update/common/text/russianFF.gxt" -t "tools/GXTCompiler/tables/iv_table_rus_pc.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
rem Japanese dialogue uses the high bit on ~z~. Keep the menu and control tags in their original encoding.
if not exist build mkdir build || exit /b 1
powershell -NoProfile -Command "$ErrorActionPreference = 'Stop'; $text = [IO.File]::ReadAllText('text/japaneseFF.txt'); $tag = -join ('~z~'.ToCharArray() | ForEach-Object { [char](0x8000 -bor [int]$_) }); [IO.File]::WriteAllText('build/japaneseFF.txt', $text.Replace('~z~', $tag), [Text.Encoding]::UTF8)" || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "build/japaneseFF.txt" -o "data/update/common/text/japaneseFF.gxt" -t "tools/GXTCompiler/tables/iv_table_jpn_pc.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1

rem The episode font atlases extend the PC Japanese character table.
for %%E in (TLAD TBoGT) do (
    if not exist "data\update\%%E\common\text" mkdir "data\update\%%E\common\text" || exit /b 1
    copy /b /y "tools\GXTCompiler\tables\iv_table_jpn_pc.txt"+"tools\GXTCompiler\tables\iv_table_jpn_%%E.txt" "build\iv_table_jpn_%%E.txt" >nul || exit /b 1
    "tools\GXTCompiler\gxt.exe" -i "text/%%E/japanese.txt" -o "data/update/%%E/common/text/japanese.gxt" -t "build/iv_table_jpn_%%E.txt" -h1 -k JENKINS -w1 -m0 -d0 -~ || exit /b 1
)
exit /b 0
