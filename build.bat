@echo off
where cl.exe >nul 2>nul
if %errorlevel% neq 0 (
    echo [Error] cl.exe not found. Please run this from Developer Command Prompt for VS.
    pause
    exit /b 1
)

echo Target architecture: %VSCMD_ARG_TGT_ARCH%
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo [Warning] This is not an x64 build environment, so the exe will be 32-bit.
    echo           For a 64-bit exe, open "x64 Native Tools Command Prompt for VS" and run build.bat again.
    echo.
)

echo [1/2] Compiling resource (resource.rc)...
rc.exe resource.rc
if %errorlevel% neq 0 (
    echo [Error] rc.exe failed!
    pause
    exit /b 1
)

echo [2/2] Compiling C++ source (SapiTtsTool.cpp)...
cl.exe /EHsc /O2 /MT SapiTtsTool.cpp resource.res /link /SUBSYSTEM:WINDOWS
if %errorlevel% neq 0 (
    echo [Error] cl.exe failed!
    pause
    exit /b 1
)

echo.
echo [Success] Built SapiTtsTool.exe!
pause
