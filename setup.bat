@echo off
chcp 437 >nul
setlocal EnableDelayedExpansion
cd /d "%~dp0"

rem === KDrvBuild all-in-one setup (everything except cleanup.bat) ===
rem === FIXED ORDER - do not reorder:
rem   1. PACK .exe      2. PACK .sys      3. SIGN .sys
rem   4. ADD cert       5. ENABLE test/debug mode      6. REBOOT
rem === One-shot random cert: new CN + new random PFX password each run. ===
rem === Run from the U disk as Administrator. ===

echo [*] setup.bat started - KDrvBuild all-in-one, one-shot cert mode

set "STATE=%~dp0cert_state.txt"
set "NOSIGN=%~dp0setup_nosign.cfg"
set "OUTDIR=build"

rem --- admin check ---
net session >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Run as Administrator - certutil / bcdedit / shutdown need elevation.
    goto :fail
)

rem --- cert pre-check on EVERY start: CHECK ONLY, install is Step 4 ---
if exist "%STATE%" (
    echo [CERT] state found - Step 3 will rotate to a fresh random cert
) else (
    echo [CERT] no cert_state.txt - Step 3 will generate the first random cert
)

rem ============================================================
rem Step 0 (preparation): load MSVC x64 env so cl/link are on PATH
rem ============================================================
echo.
echo [*] Step 0: loading VC environment
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -property installationPath`) do set "VCVARS=%%i\VC\Auxiliary\Build\vcvarsall.bat"
)
if not defined VCVARS goto :fallback
if exist "%VCVARS%" goto :loadenv

:fallback
for %%P in (
    "C:\Program Files\Microsoft Visual Studio\2026\Community\VC\Auxiliary\Build\vcvarsall.bat"
    "C:\Program Files\Microsoft Visual Studio\2026\Professional\VC\Auxiliary\Build\vcvarsall.bat"
    "C:\Program Files\Microsoft Visual Studio\2026\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
    "C:\Program Files\Microsoft Visual Studio\2026\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
    "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat"
    "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
) do (
    if not defined VCVARS if exist %%P set "VCVARS=%%~P"
)
if not defined VCVARS (
    echo [ERROR] vcvarsall.bat not found. Install VS 2026 C++ desktop workload.
    goto :fail
)

:loadenv
call "%VCVARS%" x64 >nul 2>&1
where cl.exe >nul 2>&1
if errorlevel 1 (
    echo [ERROR] cl.exe not on PATH after loading environment.
    goto :fail
)
echo [OK] cl.exe ready

rem ============================================================
rem Step 1: PACK .exe
rem cert_state.h is header-only; userland.cpp adds the USER-mode branch.
rem ============================================================
echo.
echo [*] Step 1: packing .exe
if not exist bin mkdir bin
cd /d "%~dp0src"
cl.exe /nologo /EHsc /std:c++17 /O2 /D_CRT_SECURE_NO_WARNINGS main.cpp builder.cpp checker.cpp loader.cpp gui.cpp userland.cpp /Fe:..\bin\KDrvBuild.exe /link user32.lib gdi32.lib shell32.lib advapi32.lib
if errorlevel 1 (
    echo [FAIL] Step 1: cl.exe compile error - see the Cxxxx lines above.
    echo        Nothing else was changed; no reboot.
    goto :fail
)
cd /d "%~dp0"
if not exist bin\KDrvBuild.exe (
    echo [FAIL] Step 1: bin\KDrvBuild.exe not produced.
    goto :fail
)
echo [OK] bin\KDrvBuild.exe

rem ============================================================
rem Step 2: PACK .sys (no signing yet - strict order)
rem A temp cfg disables the tool's built-in auto-sign for this run.
rem ============================================================
echo.
echo [*] Step 2: packing .sys
rem inherit wdk.cfg (custom WDK paths etc.), then force SIGN=off
if exist wdk.cfg ( type wdk.cfg > "%NOSIGN%" ) else ( copy /y nul "%NOSIGN%" >nul 2>&1 )
>> "%NOSIGN%" echo SIGN=off
bin\KDrvBuild.exe watch --no-load --cfg "%NOSIGN%"
del "%NOSIGN%" >nul 2>&1
set "SYSCOUNT=0"
for %%F in ("%OUTDIR%\*.sys") do set /a SYSCOUNT+=1
if "%SYSCOUNT%"=="0" (
    echo [FAIL] Step 2: no .sys produced in %OUTDIR%\.
    goto :fail
)
echo [OK] %SYSCOUNT% .sys file(s) in %OUTDIR%\

rem ============================================================
rem Step 3 prep: rotate to a ONE-SHOT random cert on the U disk.
rem This is NOT "adding the cert to the PC": the generated cert is removed
rem from CurrentUser\My immediately, so Step 4 remains the install step.
rem Password only travels through the for /f pipe into a bat variable.
rem cert_state.txt never contains the password.
rem ============================================================
echo.
echo [*] Step 3 prep: rotating to a fresh random cert
rem Cover the case "ran setup again without cleanup": purge previous round
rem by its exact thumbprint, then burn its U disk material.
if exist "%STATE%" (
    set "OLDTHUMB="
    for /f "usebackq tokens=1,* delims==" %%a in ("%STATE%") do if "%%a"=="THUMB" set "OLDTHUMB=%%b"
    if defined OLDTHUMB powershell -NoProfile -ExecutionPolicy Bypass -Command "Get-ChildItem Cert:\CurrentUser\My,Cert:\LocalMachine\Root,Cert:\LocalMachine\TrustedPublisher -ErrorAction SilentlyContinue | Where-Object { $_.Thumbprint -eq '!OLDTHUMB!' } | Remove-Item -Force"
    del /f /q "%~dp0KDrvTest-*.pfx" "%~dp0KDrvTest-*.cer" "%STATE%" >nul 2>&1
    echo [OK] previous round purged by thumbprint
)

set "CERTNAME="
set "PFXPWD="
set "THUMB="
set "PFXNAME="
set "CERNAME="
rem No pipe characters inside the PowerShell line: cmd for /f parses them.
for /f "tokens=1,* delims==" %%a in ('powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $h=[System.Guid]::NewGuid().ToString('N').Substring(0,8); $cn='KDrvTest-'+$h; $pw=[System.Guid]::NewGuid().ToString('N')+[System.Guid]::NewGuid().ToString('N'); $pfx=Join-Path '%~dp0' ($cn+'.pfx'); $cer=Join-Path '%~dp0' ($cn+'.cer'); $c=New-SelfSignedCertificate -Type CodeSigningCert -Subject ('CN='+$cn) -KeyExportPolicy Exportable -CertStoreLocation Cert:\CurrentUser\My -NotAfter (Get-Date).AddDays(30); $p=ConvertTo-SecureString -String $pw -Force -AsPlainText; $null=Export-PfxCertificate -Cert $c -FilePath $pfx -Password $p; $null=Export-Certificate -Cert $c -FilePath $cer -Force; Remove-Item -Path ('Cert:\CurrentUser\My\' + $c.Thumbprint) -Force; Write-Output ('CN='+$cn); Write-Output ('PW='+$pw); Write-Output ('THUMB='+$c.Thumbprint); Write-Output ('PFX='+$cn+'.pfx'); Write-Output ('CER='+$cn+'.cer')"') do (
    if "%%a"=="CN" set "CERTNAME=%%b"
    if "%%a"=="PW" set "PFXPWD=%%b"
    if "%%a"=="THUMB" set "THUMB=%%b"
    if "%%a"=="PFX" set "PFXNAME=%%b"
    if "%%a"=="CER" set "CERNAME=%%b"
)
if not defined CERTNAME goto :pfxfail
if not defined PFXPWD goto :pfxfail
if not defined THUMB goto :pfxfail
set "PFX=%~dp0%PFXNAME%"
set "CER=%~dp0%CERNAME%"
if not exist "%PFX%" goto :pfxfail
if not exist "%CER%" goto :pfxfail
> "%STATE%" echo CN=%CERTNAME%
>>"%STATE%" echo THUMB=%THUMB%
>>"%STATE%" echo PFX=%PFXNAME%
>>"%STATE%" echo CER=%CERNAME%
echo [OK] one-shot cert %CERTNAME% - random password, never written to disk
goto :pfxready

:pfxfail
echo [FAIL] cannot create the one-shot PFX / CER on the U disk.
echo         Check PowerShell / write permission on the U disk.
goto :fail

:pfxready

rem ============================================================
rem Step 3: SIGN .sys
rem Only ...\bin\<ver>\x64\signtool.exe is usable on x64 Windows.
rem Sign with the PFX directly: the PC may not have the cert yet (Step 4).
rem ============================================================
echo.
echo [*] Step 3: signing .sys
set "SIGNTOOL="
for %%R in (
    "%ProgramFiles(x86)%\Windows Kits\10\bin"
    "%ProgramFiles%\Windows Kits\10\bin"
    "C:\Program Files (x86)\Windows Kits\10\bin"
    "C:\Program Files\Windows Kits\10\bin"
    "D:\Program Files (x86)\Windows Kits\10\bin"
    "D:\Windows Kits\10\bin"
) do (
    if exist "%%~R" (
        for /d %%V in ("%%~R\*") do (
            if exist "%%V\x64\signtool.exe" (
                if not defined SIGNTOOL set "SIGNTOOL=%%V\x64\signtool.exe"
            )
        )
    )
)
if not defined SIGNTOOL (
    for /f "delims=" %%i in ('where signtool.exe 2^>nul') do (
        set "P=%%i"
        if /i not "!P:\x64\=!"=="!P!" if not defined SIGNTOOL set "SIGNTOOL=!P!"
    )
)
if not defined SIGNTOOL (
    echo [FAIL] Step 3: x64 signtool.exe not found. Install WDK.
    goto :fail
)
set "P=!SIGNTOOL!"
if /i "!P:\x64\=!"=="!P!" (
    echo [FAIL] Step 3: picked a non-x64 signtool: !SIGNTOOL!
    goto :fail
)
echo [OK] signtool (x64): !SIGNTOOL!

set "SIGNOK=0"
for %%F in ("%OUTDIR%\*.sys") do (
    echo [*] signing %%~nxF
    "!SIGNTOOL!" sign /fd SHA256 /f "%PFX%" /p "%PFXPWD%" "%%~fF" >nul
    if errorlevel 1 (
        echo [FAIL] sign %%~nxF
    ) else (
        echo [OK] %%~nxF
        set /a SIGNOK+=1
    )
)
if not "%SIGNOK%"=="%SYSCOUNT%" (
    echo [FAIL] Step 3: signed !SIGNOK! / %SYSCOUNT% only.
    goto :fail
)
rem Chain verification is done at the end of Step 4: the root cert is not
rem trusted yet at this point, so "signtool verify /pa" would falsely fail.
echo [OK] all %SYSCOUNT% .sys signed

rem ============================================================
rem Step 4: ADD cert into this PC (private key + trust stores)
rem ============================================================
echo.
echo [*] Step 4: adding %CERTNAME% to this PC
if not exist "%PFX%" goto :certfail
if not exist "%CER%" goto :certfail
rem Remove any leftovers first, so the PC ends up with exactly the cert
rem that matches the PFX used in Step 3 - idempotent across reruns.
powershell -NoProfile -ExecutionPolicy Bypass -Command "Get-ChildItem Cert:\CurrentUser\My,Cert:\LocalMachine\Root,Cert:\LocalMachine\TrustedPublisher | Where-Object { $_.Subject -like '*KDrvTest*' } | Remove-Item -Force"
certutil -user -delstore My "%CERTNAME%" >nul 2>&1
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $p=ConvertTo-SecureString -String '%PFXPWD%' -Force -AsPlainText; $null=Import-PfxCertificate -FilePath '%PFX%' -CertStoreLocation Cert:\CurrentUser\My -Password $p"
if errorlevel 1 goto :certfail
certutil -addstore -f Root "%CER%" >nul 2>&1
certutil -addstore -f TrustedPublisher "%CER%" >nul 2>&1
certutil -user -store My "%CERTNAME%" >nul 2>&1
if errorlevel 1 goto :certfail
echo [OK] certificate installed - private key + Root + TrustedPublisher
goto :certdone

:certfail
echo [FAIL] Step 4: cannot install %CERTNAME% from the U disk PFX / CER.
goto :fail

:certdone
echo [*] re-verifying signatures now that the root is trusted ...
set "VOK=0"
for %%F in ("%OUTDIR%\*.sys") do (
    "!SIGNTOOL!" verify /pa "%%~fF" >nul 2>&1
    if errorlevel 1 (
        echo [WARN] verify failed on %%~nxF
    ) else (
        set /a VOK+=1
    )
)
echo [VERIFY] !VOK! / %SYSCOUNT% chain-verified

rem ============================================================
rem Step 5: ENABLE test signing + kernel debug mode
rem (symmetric to cleanup.bat which turns both off)
rem ============================================================
echo.
echo [*] Step 5: enabling test mode
bcdedit /set testsigning on
if errorlevel 1 goto :bcdfail
rem /set's exit code is authoritative; bcdedit /enum text is localized on
rem Chinese Windows, so do NOT parse it with findstr (false negatives).
bcdedit /debug on >nul 2>&1
if errorlevel 1 (
    echo [WARN] kernel debug mode not enabled - testsigning is on
) else (
    echo [OK] testsigning on, debug on
)

rem ============================================================
rem Step 6: REBOOT (always last)
rem ============================================================
echo.
echo [*] Step 6: rebooting
shutdown /r /t 5 /c "KDrvBuild setup"
echo [OK] reboot in 5 seconds. Keep the U disk plugged in.
echo     After reboot: DOUBLE-CLICK bin\KDrvBuild.exe - no terminal, no args.
echo     It self-elevates and loads the MSVC environment on its own.
echo     GUI mode: change a .ksrc trigger -^> progress bars -^> load -^> OK box.
echo     (setup.bat is idempotent; relaunching rotates the cert and repeats all 6 steps).
echo     Ctrl+C here cancels ONLY the reboot.
exit /b 0

:bcdfail
echo.
echo [ERROR] bcdedit failed. Secure Boot may protect this value.
echo         Disable Secure Boot in BIOS and rerun setup.bat.
echo         Certificate was already added; no reboot was done.
goto :fail

:fail
if exist "%NOSIGN%" del "%NOSIGN%" >nul 2>&1
echo.
echo [*] Stopped at the failing step. No reboot performed.
pause
exit /b 1
