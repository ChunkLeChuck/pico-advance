@echo off
rem Pico Advance @VERSION@: write the bootloader (lk_a) with SP Flash Tool v5 in console mode.
rem The scatter files tick lk_a alone, so nothing else on the console is written.
rem make_release.sh gives this file its version and CRLF line ends.
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0"
set "PKG=%CD%"
title Pico Advance flash

echo Pico Advance @VERSION@
echo.
echo   1  Install Pico Advance
echo   2  Back to stock
echo.
choice /c 12 /n /m "Press 1 or 2: "
set "WHICH=pico-advance"
set "AFTER=put the card in and switch it on: the shelf starts."
if errorlevel 2 set "WHICH=stock"
if errorlevel 2 set "AFTER=switch it on: it starts Android."
if not exist "%PKG%\%WHICH%\MT6785_Android_scatter.txt" goto nopackage

rem SP Flash Tool v5 (flash_tool.exe with MTK_AllInOne_DA.bin beside it): up to three folders
rem below this package's folder, its parent or the one above; the first find wins. "Extract All"
rem puts each zip in a folder of its own, so the two packages meet two levels up.
echo.
echo Looking for SP Flash Tool...
set "FT="
for %%A in ("%PKG%" "%PKG%\.." "%PKG%\..\..") do if not defined FT (
	set "ROOT=%%~fA"
	call :search
)

:ask
if defined FT goto found
echo.
echo SP Flash Tool v5 was not found. Unzip gammaos-pico-kpa-windows-tools.zip into the folder
echo that holds this package, then run flash.bat again. Or drag flash_tool.exe onto this window
echo and press Enter.
set /p "FT=> "
if not defined FT goto ask
set "FT=%FT:"=%"
if exist "%FT%\flash_tool.exe" set "FT=%FT%\flash_tool.exe"
for %%F in ("%FT%") do if /i "%%~nxF"=="flash_tool.exe" if exist "%%~F" set "FT=%%~fF"& goto found
echo That is not flash_tool.exe: "%FT%"
set "FT="
goto ask

:found
for %%F in ("%FT%") do set "FTDIR=%%~dpF"
if not exist "%FTDIR%MTK_AllInOne_DA.bin" goto nodaagent
echo.
echo SP Flash Tool: "%FT%"
echo Writes:        %WHICH%\lk_a
echo.
echo 1. Switch the console off.
echo 2. Connect it to this PC by USB within 2 minutes. Keep it connected until this window says Done.
echo.
pushd "%FTDIR%"
start "" /wait "%FT%" -d "%FTDIR%MTK_AllInOne_DA.bin" -s "%PKG%\%WHICH%\MT6785_Android_scatter.txt" -c download
set "RC=%ERRORLEVEL%"
popd
echo.
if not "%RC%"=="0" goto failed
echo Done. Unplug the console, then %AFTER%
goto end

:failed
echo SP Flash Tool stopped with error %RC%. Read the lines above.
echo Check that the console was off and that the cable carries data, then run this file again.
echo On Windows 7 or 8, first install MediaTek's USB driver from the windows-tools zip.
echo A failed flash can always be done again.
goto end

:nopackage
echo The %WHICH% folder is missing. Unzip the whole package first, then run flash.bat from it.
goto end

:nodaagent
echo "%FTDIR%" has no MTK_AllInOne_DA.bin. Use SP Flash Tool v5 from the GammaOS Pico windows-tools package.

:end
echo.
pause
exit /b

:search
rem The folder goes to :try in DIR, not as an argument: call would expand a % in it again.
set "DIR=%ROOT%"& call :try
for /d %%B in ("%ROOT%\*") do set "DIR=%%~fB"& call :try
for /d %%B in ("%ROOT%\*") do for /d %%C in ("%%~B\*") do set "DIR=%%~fC"& call :try
for /d %%B in ("%ROOT%\*") do for /d %%C in ("%%~B\*") do for /d %%D in ("%%~C\*") do set "DIR=%%~fD"& call :try
exit /b

:try
if defined FT exit /b
if exist "%DIR%\flash_tool.exe" if exist "%DIR%\MTK_AllInOne_DA.bin" set "FT=%DIR%\flash_tool.exe"
exit /b
