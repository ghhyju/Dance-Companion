@echo off
set VSLANG=1033
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64
if errorlevel 1 exit /b %errorlevel%
cmake -S "%~dp0." -B "%~dp0build-0.2.6" -G Ninja -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b %errorlevel%
cmake --build "%~dp0build-0.2.6" --parallel 3
if errorlevel 1 exit /b %errorlevel%
ctest --test-dir "%~dp0build-0.2.6" --output-on-failure
exit /b %errorlevel%
