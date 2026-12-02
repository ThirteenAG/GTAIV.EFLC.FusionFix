"tools\GXTCompiler\gxt.exe" -i "text/americanFF.txt" -o "data/update/common/text/americanFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/frenchFF.txt" -o "data/update/common/text/frenchFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/germanFF.txt" -o "data/update/common/text/germanFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/italianFF.txt" -o "data/update/common/text/italianFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/spanishFF.txt" -o "data/update/common/text/spanishFF.gxt" -t "tools/GXTCompiler/tables/iv_table.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/russianFF.txt" -o "data/update/common/text/russianFF.gxt" -t "tools/GXTCompiler/tables/iv_table_rus_pc.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1
"tools\GXTCompiler\gxt.exe" -i "text/japaneseFF.txt" -o "data/update/common/text/japaneseFF.gxt" -t "tools/GXTCompiler/tables/iv_table_jpn_pc.txt" -h1 -k JENKINS -w1 -m0 || exit /b 1

"tools\GXTCompiler\gxt.exe" -i "text/japanese.txt" -o "data/update/common/text/japanese.gxt" -t "tools/GXTCompiler/tables/iv_table_jpn_pc.txt" -h1 -k JENKINS -w1 -m0 -d0 -~ || exit /b 1

rem The episode font atlases extend the PC Japanese character table.
if not exist build mkdir build
for %%E in (TLAD TBoGT) do (
    copy /b /y "tools\GXTCompiler\tables\iv_table_jpn_pc.txt"+"tools\GXTCompiler\tables\iv_table_jpn_%%E.txt" "build\iv_table_jpn_%%E.txt" >nul || exit /b 1
    "tools\GXTCompiler\gxt.exe" -i "text/%%E/japanese.txt" -o "data/update/%%E/common/text/japanese.gxt" -t "build/iv_table_jpn_%%E.txt" -h1 -k JENKINS -w1 -m0 -d0 -~ || exit /b 1
)
