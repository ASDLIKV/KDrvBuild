@echo off
chcp 437 >nul
setlocal EnableDelayedExpansion
cd /d "%~dp0"

rem === KDrvBuild cleanup ===
rem === Fixed order: stop services -> burn U disk key material and cert ->
rem                 disable test/debug mode -> reboot ===
rem === One-shot cert: NEVER export the old private key, just delete it. ===
rem === Run this from the U disk as Administrator, then remove the U disk ===

set "STATE=%~dp0cert_state.txt"

rem --- admin check (bcdedit / certutil / shutdown all need it) ---
net session >nul 2>&1
if errorlevel 1 (
    echo [ERROR] This script must be run as Administrator.
    echo         Right-click cleanup.bat -^> Run as administrator.
    goto :fail
)

echo.
echo [*] Step 0: stop and delete KDrv_* services
for %%F in ("%~dp0build\*.sys") do (
    sc.exe stop "KDrv_%%~nF" >nul 2>&1
    sc.exe delete "KDrv_%%~nF" >nul 2>&1
)
echo [OK] services cleaned

echo.
echo [*] Step 1: read the one-shot cert state from the U disk
rem No key export here. The old random cert is disposable by design, and
rem "cannot export a non-exportable private key" cannot happen anymore.
set "THUMB="
if exist "%STATE%" (
    for /f "usebackq tokens=1,* delims==" %%a in ("%STATE%") do if "%%a"=="THUMB" set "THUMB=%%b"
)
if defined THUMB (
    echo [OK] state loaded - thumb %THUMB%
) else (
    echo [WARN] no cert_state.txt / no THUMB - will skip precise cert removal
)
goto :keyready

:keyready

echo.
echo [*] Step 2: REMOVE the signing certificate and burn U disk material
if defined THUMB (
    powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; Get-ChildItem Cert:\CurrentUser\My,Cert:\LocalMachine\Root,Cert:\LocalMachine\TrustedPublisher -ErrorAction SilentlyContinue | Where-Object { $_.Thumbprint -eq '%THUMB%' } | Remove-Item -Force"
    if errorlevel 1 (
        echo [FAIL] Step 2: cert removal failed - not touching BCD, not rebooting.
        goto :fail
    )
    del /f /q "%~dp0KDrvTest-*.pfx" "%~dp0KDrvTest-*.cer" "%STATE%" >nul 2>&1
    echo [OK] cert %THUMB% removed from Root / TrustedPublisher / CurrentUser\My
    echo [OK] U disk PFX / CER / cert_state.txt burned
) else (
    echo [WARN] no state - no cert removed
)

echo.
echo [*] Step 3: DISABLE test signing and kernel debug mode
bcdedit /set testsigning off
if errorlevel 1 goto :bcdfail
bcdedit /debug off >nul 2>&1
rem Trust /set exit code only; /enum text is localized on Chinese Windows.
echo [OK] testsigning off, debug off

echo.
echo [*] Step 4: REBOOT (last step)
echo     You may remove the U disk now or after reboot.
shutdown /r /t 5 /c "KDrvBuild cleanup"
echo [OK] reboot scheduled in 5 seconds. Ctrl+C here to cancel the reboot only.
exit /b 0

:bcdfail
echo.
echo [ERROR] bcdedit failed. Secure Boot may protect this value.
echo         Disable Secure Boot in BIOS, or do NOT reboot yet.
goto :fail

:fail
echo.
echo [*] Stopped at the failing step. No reboot performed.
pause
exit /b 1
