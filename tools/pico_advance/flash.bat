@echo off
rem Pico Advance @VERSION@: write the bootloader (lk_a and lk_b) with SP Flash Tool v5 in console mode.
rem The scatter files tick the two bootloader slots alone, so nothing else on the console is written.
rem make_release.sh gives this file its version and CRLF line ends. "flash.bat 1" or "flash.bat 2"
rem skips the question (Pico Advance Setup runs it so).
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0"
set "PKG=%CD%"
title Pico Advance flash

echo Pico Advance @VERSION@
echo.
if "%~1"=="1" goto pick1
if "%~1"=="2" goto pick2
echo   1  Install Pico Advance
echo   2  Back to stock
echo.
choice /c 12 /n /m "Press 1 or 2: "
goto picked
:pick1
echo Install Pico Advance
cmd /c exit 1
goto picked
:pick2
echo Back to stock
cmd /c exit 2
:picked
set "WHICH=pico-advance"
rem the console starts by itself after the flash: without the card, that start is Android's
set "BEFORE=Put the Pico Advance card in the console, then switch the console off."
set "AFTER=Unplug the console. It starts by itself, on the shelf when the card is in. If Android starts, the card was not in: switch the console off, put the card in, switch it on."
if errorlevel 2 set "WHICH=stock"
if errorlevel 2 set "BEFORE=Switch the console off."
if errorlevel 2 set "AFTER=Unplug the console. It starts Android by itself."
if not exist "%PKG%\%WHICH%\MT6785_Android_scatter.txt" goto nopackage

rem SP Flash Tool v5 (flash_tool.exe with MTK_AllInOne_DA.bin beside it): the package's own
rem "SP Flash Tool v5.1924" folder, else up to three folders below this package's folder, its
rem parent or the one above; the first find wins.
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
echo SP Flash Tool v5 was not found: the "SP Flash Tool v5.1924" folder of this package is
echo missing. Extract the whole zip again, then run flash.bat again. Or drag flash_tool.exe of
echo SP Flash Tool v5 onto this window and press Enter.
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
echo Writes:        %WHICH% to lk_a and lk_b
echo.
echo 1. %BEFORE%
echo 2. Connect it to this PC by USB within 2 minutes. Keep it connected until this window says Done.
echo.
pushd "%FTDIR%"
start "" /wait "%FT%" -d "%FTDIR%MTK_AllInOne_DA.bin" -s "%PKG%\%WHICH%\MT6785_Android_scatter.txt" -c download
set "RC=%ERRORLEVEL%"
popd
echo.
if not "%RC%"=="0" goto failed
echo Done. %AFTER%
goto end

:failed
echo SP Flash Tool stopped with error %RC%. Read the lines above.
echo Check that the console was off and that the cable carries data, then run this file again.
echo A failed flash can always be done again.
goto end

:nopackage
echo The %WHICH% folder is missing. Unzip the whole package first, then run flash.bat from it.
goto end

:nodaagent
echo "%FTDIR%" has no MTK_AllInOne_DA.bin. Use the SP Flash Tool v5.1924 folder of this package.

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
