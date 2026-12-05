@echo off
where cl.exe >nul 2>nul
if %errorlevel% neq 0 (
    echo [Error] cl.exe not found. Please run this from Developer Command Prompt for VS.
    pause
    exit /b 1
)

echo [1/2] Compiling resource (resource.rc)...
rc.exe resource.rc
if %errorlevel% neq 0 (
    echo [Error] rc.exe failed!
    pause
    exit /b 1
)

echo [2/2] Compiling C++ source (SapiTtsTool.cpp)...
cl.exe /EHsc /O2 SapiTtsTool.cpp resource.res /link /SUBSYSTEM:WINDOWS
if %errorlevel% neq 0 (
    echo [Error] cl.exe failed!
    pause
    exit /b 1
)

echo.
echo [Success] Built SapiTtsTool.exe!
pause
