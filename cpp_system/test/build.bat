@echo off
REM build.bat
REM Скрипт сборки под Windows VS 2019

mkdir build 2>nul
cd build
cmake .. -G "Visual Studio 16 2019" -A x64
cmake --build . --config Release
cd ..
echo Build completed.