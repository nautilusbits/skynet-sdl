@echo off
rem build [dist-host|dev|release|test|dist|dist-linux|dist-android|android|clean] [cmake -D arguments]
rem Fetches the pinned CMake (cmake\tools.lock) and hands over to
rem cmake\build.cmake. Needs git and the internet: docs\building.md.
setlocal EnableExtensions DisableDelayedExpansion
set "ROOT=%~dp0"
set "HOST=windows-x86_64"
set "SYS=%SystemRoot%\System32"
if not defined SKYNET_TOOLS_DIR set "SKYNET_TOOLS_DIR=%ROOT%out\tools"

for /f "usebackq eol=# tokens=1-5" %%a in ("%ROOT%cmake\tools.lock") do if "%%a %%b"=="cmake %HOST%" call :pin %%c %%d %%e
set "DIR=%SKYNET_TOOLS_DIR%\cmake-%VERSION%-%HOST%"
set "CMAKE=%DIR%\bin\cmake.exe"
if exist "%CMAKE%" goto :run
call :fetch
if errorlevel 1 exit /b 1

:run
rem Below-normal priority, inherited by Ninja and the compilers: the desktop
rem stays responsive while a build runs.
start "" /b /wait /belownormal "%CMAKE%" -DHOST=%HOST% -P "%ROOT%cmake\build.cmake" -- %*
exit /b %ERRORLEVEL%

:pin
set "VERSION=%~1"
set "SHA256=%~2"
set "URL=%~3"
exit /b 0

rem Hashed before it is unpacked, into a folder of its own, then renamed: a
rem broken download never looks like a finished one.
:fetch
set "PART=%DIR%.part-%RANDOM%"
mkdir "%PART%"
if errorlevel 1 exit /b 1
echo Fetching CMake %VERSION%
"%SYS%\curl.exe" -fL --retry 3 --silent --show-error -o "%PART%.zip" "%URL%"
if errorlevel 1 goto :fetch_failed
set "ACTUAL="
for /f "skip=1 delims=" %%h in ('%SYS%\certutil.exe -hashfile "%PART%.zip" SHA256') do if not defined ACTUAL set "ACTUAL=%%h"
if /i not "%ACTUAL: =%"=="%SHA256%" echo ERROR: wrong SHA-256 of %URL%& goto :fetch_failed
"%SYS%\tar.exe" -xf "%PART%.zip" -C "%PART%" --strip-components=1
if errorlevel 1 goto :fetch_failed
move "%PART%" "%DIR%" >nul
if errorlevel 1 goto :fetch_failed
del "%PART%.zip"
exit /b 0

:fetch_failed
echo ERROR: CMake could not be fetched.
del "%PART%.zip" 2>nul
rmdir /s /q "%PART%"
exit /b 1
