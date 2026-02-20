@echo off
setlocal EnableExtensions

set "SCRIPT_DIR=%~dp0"
if "%SCRIPT_DIR:~-1%"=="\" set "SCRIPT_DIR=%SCRIPT_DIR:~0,-1%"

set "ENGINE_ROOT=D:\epic\UE_5.7"
set "RUN_UAT=%ENGINE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat"
set "PLUGIN_UPLUGIN=%SCRIPT_DIR%\Plugins\SignalBus\SignalBus.uplugin"
set "PACKAGE_DIR=%SCRIPT_DIR%\Dist\SignalBus"
set "DEST_DIR=%ENGINE_ROOT%\Engine\Plugins\Marketplace\SignalBus"

set "TARGET_PLATFORMS=%~1"
if "%TARGET_PLATFORMS%"=="" set "TARGET_PLATFORMS=Win64"

if not exist "%RUN_UAT%" (
	echo ERROR: RunUAT not found at "%RUN_UAT%"
	exit /b 1
)

if not exist "%PLUGIN_UPLUGIN%" (
	echo ERROR: Plugin descriptor not found at "%PLUGIN_UPLUGIN%"
	exit /b 1
)

echo.
echo [1/3] Cleaning previous package output...
if exist "%PACKAGE_DIR%" (
	rmdir /s /q "%PACKAGE_DIR%"
	if exist "%PACKAGE_DIR%" (
		echo ERROR: Failed to clean package directory "%PACKAGE_DIR%"
		exit /b 1
	)
)

echo.
echo [2/3] Packaging SignalBus plugin...
echo       Platforms: %TARGET_PLATFORMS%
call "%RUN_UAT%" BuildPlugin -Plugin="%PLUGIN_UPLUGIN%" -Package="%PACKAGE_DIR%" -TargetPlatforms="%TARGET_PLATFORMS%"
if errorlevel 1 (
	echo ERROR: BuildPlugin failed.
	exit /b 1
)

echo.
echo [3/3] Copying package to engine marketplace plugin path...
if exist "%DEST_DIR%" (
	rmdir /s /q "%DEST_DIR%"
	if exist "%DEST_DIR%" (
		echo ERROR: Failed to remove existing destination "%DEST_DIR%"
		exit /b 1
	)
)

robocopy "%PACKAGE_DIR%" "%DEST_DIR%" /MIR /NFL /NDL /NJH /NJS /NP >nul
set "ROBOCOPY_EXIT=%ERRORLEVEL%"
if %ROBOCOPY_EXIT% GEQ 8 (
	echo ERROR: Copy failed with robocopy exit code %ROBOCOPY_EXIT%.
	exit /b %ROBOCOPY_EXIT%
)

echo.
echo Success.
echo Packaged plugin: "%PACKAGE_DIR%"
echo Installed plugin: "%DEST_DIR%"

exit /b 0
