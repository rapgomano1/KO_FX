@echo off
cd /d "%~dp0"
cmake -B build -G "Visual Studio 17 2022" -A x64 || goto error
cmake --build build --config Release --parallel || goto error
"%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe" installer\KO_FX.iss || goto error
echo LISTO: dist\KO_FX_SETUP.exe
pause
exit /b 0
:error
echo Fallo. Copia el primer mensaje de error.
pause
exit /b 1
