@echo off
cd /d "%~dp0"
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/6.10.1/msvc2022_64
if errorlevel 1 exit /b 1
cmake --build build --config Release --parallel
if errorlevel 1 exit /b 1
start "" "%~dp0build\Release\EasyRecord.exe"
