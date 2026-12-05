@echo off
setlocal

:: 1. 輸入版本號
set /p "VER=Enter version (e.g. 1.0.0): "
if "%VER%"=="" (
    echo Version cannot be empty.
    pause
    exit /b
)

:: 若使用者誤輸入開頭的 v 或 V，自動去掉
if /i "%VER:~0,1%"=="v" set "VER=%VER:~1%"

set "TEMP_DIR=SapiTtsTool"
set "ZIP_NAME=SapiTtsTool-v%VER%-win-x64.zip"

:: 2. 清理舊暫存並建立新目錄
if exist "%TEMP_DIR%" rmdir /s /q "%TEMP_DIR%"
mkdir "%TEMP_DIR%"

:: 3. 複製檔案
copy /y "SapiTtsTool.exe" "%TEMP_DIR%\" >nul
copy /y "Unlock_TW_Voices.reg" "%TEMP_DIR%\" >nul
copy /y "Unlock_TW_Voices_Remove.reg" "%TEMP_DIR%\" >nul
copy /y "README.md" "%TEMP_DIR%\" >nul

:: 4. 呼叫 PowerShell 進行壓縮
echo Compressing %ZIP_NAME% ...
powershell -NoProfile -Command "Compress-Archive -Path '%TEMP_DIR%\*' -DestinationPath '%ZIP_NAME%' -Force"

:: 5. 計算 SHA256 (使用 Windows 內建 certutil)
echo.
echo SHA256 Hash:
certutil -hashfile "%ZIP_NAME%" SHA256 | findstr /v "hash"

:: 6. 刪除暫存目錄
rmdir /s /q "%TEMP_DIR%"

echo.
echo Done! Created %ZIP_NAME%
pause
