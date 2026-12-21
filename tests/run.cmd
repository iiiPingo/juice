@echo off
rem Builds and runs the status.txt and look tests with Visual Studio. Exit code 0 = all passed.
setlocal
cd /d "%~dp0"
set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1
if not exist out mkdir out
cl /nologo /std:c++17 /EHsc /O2 /MT /W3 /utf-8 /permissive- /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Foout\ status_test.cpp ..\src\status.cpp ..\src\util.cpp /Feout\status_test.exe /link /SUBSYSTEM:CONSOLE shell32.lib ole32.lib user32.lib advapi32.lib
if errorlevel 1 exit /b 1
out\status_test.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W3 /utf-8 /permissive- /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I..\src /Foout\ look_test.cpp ..\src\gfx.cpp ..\src\look.cpp ..\src\glyphs.cpp ..\src\ui.cpp ..\src\view.cpp /Feout\look_test.exe /link /SUBSYSTEM:CONSOLE gdiplus.lib user32.lib gdi32.lib
if errorlevel 1 exit /b 1
out\look_test.exe
exit /b %errorlevel%
