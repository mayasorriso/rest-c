@echo off
rem ===========================================================================
rem Сборка и запуск всех тестов с отчётом (Windows, Visual Studio 2022+).
rem Запуск из любой папки:  tests\run_tests.bat
rem   (из Git Bash:  cmd //c tests\\run_tests.bat)
rem Отчёт: out\test-report\results.xml (JUnit) и results.log (текст).
rem Код возврата 0 - все тесты прошли.
rem Порт 8080 должен быть свободен: остановите запущенный rest_server.
rem ===========================================================================
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo vswhere.exe not found: install Visual Studio
    exit /b 2
)
set VSDIR=
rem %%VSWHERE%% раскрывается внутри дочернего cmd: "(x86)" в пути ломает разбор for
for /f "usebackq delims=" %%i in (`call "%%VSWHERE%%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
    echo Visual Studio with C++ tools not found
    exit /b 2
)

call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 2
set "CM=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%CM%\CMake\bin;%CM%\Ninja;%PATH%"

cd /d "%~dp0.."
if exist out\test-report rmdir /s /q out\test-report
mkdir out\test-report
cmake --workflow --preset test-report
set RC=%ERRORLEVEL%
echo.
echo Report: %CD%\out\test-report\results.xml
echo         %CD%\out\test-report\results.log
exit /b %RC%
