@echo off
setlocal EnableExtensions

set "SCRIPT_DIR=%~dp0"
if "%SCRIPT_DIR:~-1%"=="\" set "SCRIPT_DIR=%SCRIPT_DIR:~0,-1%"

set "ENGINE_ROOT=D:\epic\UE_5.7"
set "UE_CMD=%ENGINE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "UPROJECT=%SCRIPT_DIR%\SignalBusPlugin.uproject"
set "PACKAGE_SCRIPT=%SCRIPT_DIR%\Package.bat"

set "TARGET_PLATFORMS=%~1"
if "%TARGET_PLATFORMS%"=="" set "TARGET_PLATFORMS=Win64"

set "TEST_FILTER=%~2"
if "%TEST_FILTER%"=="" set "TEST_FILTER=SignalBus"

if not exist "%UE_CMD%" (
	echo ERROR: UnrealEditor-Cmd not found at "%UE_CMD%"
	exit /b 1
)

if not exist "%UPROJECT%" (
	echo ERROR: Project file not found at "%UPROJECT%"
	exit /b 1
)

if not exist "%PACKAGE_SCRIPT%" (
	echo ERROR: Package script not found at "%PACKAGE_SCRIPT%"
	exit /b 1
)

echo.
echo [1/2] Running automation tests...
echo       Filter: %TEST_FILTER%
call "%UE_CMD%" "%UPROJECT%" -Unattended -NoSplash -NullRHI -NoP4 -ExecCmds="Automation RunTests %TEST_FILTER%; Quit" -TestExit="Automation Test Queue Empty" -Log
if errorlevel 1 (
	echo ERROR: Automation tests failed. Packaging skipped.
	exit /b 1
)

echo.
echo [2/2] Packaging and installing plugin...
echo       Platforms: %TARGET_PLATFORMS%
call "%PACKAGE_SCRIPT%" "%TARGET_PLATFORMS%"
if errorlevel 1 (
	echo ERROR: Packaging/install failed.
	exit /b 1
)

echo.
echo Success.
echo Tests passed and plugin was packaged + installed.

exit /b 0
