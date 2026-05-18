@echo off
setlocal

set "CMAKE_EXE=D:\Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "BUILD_DIR=build"

if not exist "%CMAKE_EXE%" (
  echo [ERROR] cmake not found: %CMAKE_EXE%
  exit /b 1
)

echo [1/3] Clean old build...
if exist "%BUILD_DIR%" (
  rmdir /s /q "%BUILD_DIR%"
  if errorlevel 1 (
    echo [WARN] Failed to remove %BUILD_DIR%, retrying...
    timeout /t 2 /nobreak >nul
    rmdir /s /q "%BUILD_DIR%"
    if errorlevel 1 (
      echo [ERROR] Cannot remove %BUILD_DIR%. Close programs using it.
      exit /b 1
    )
  )
)

echo [2/3] Configure...
"%CMAKE_EXE%" -S . -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64
if errorlevel 1 exit /b 1

echo [3/3] Build Release...
"%CMAKE_EXE%" --build "%BUILD_DIR%" --config Release
if errorlevel 1 exit /b 1

echo.
echo Build success:
echo %CD%\%BUILD_DIR%\Release\SpaceDragLite.exe
exit /b 0

