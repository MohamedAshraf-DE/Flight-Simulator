@echo off
rem Builds and runs the Ring Challenge unit / simulation tests (Release, x64). Run from any directory.
rem Needs Visual Studio (x64 C++ tools) and the vcpkg headers used by the main project (glm, glew).
setlocal
set ROOT=%~dp0..
set OUT=%ROOT%\x64\tests
if not exist "%OUT%" mkdir "%OUT%"

set VCVARS=
for %%v in (18 2022) do for %%e in (Community Professional Enterprise BuildTools) do (
  if exist "%ProgramFiles%\Microsoft Visual Studio\%%v\%%e\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\%%v\%%e\VC\Auxiliary\Build\vcvars64.bat"
)
if "%VCVARS%"=="" (echo vcvars64.bat not found & exit /b 1)
call "%VCVARS%" >nul

if "%VCPKG_INCLUDE%"=="" set VCPKG_INCLUDE=C:\vcpkg\installed\x64-windows\include
cl /nologo /std:c++20 /O2 /EHsc /W3 /DNDEBUG /DGLM_ENABLE_EXPERIMENTAL /I "%VCPKG_INCLUDE%" ^
   "%ROOT%\tests\ring_challenge_tests.cpp" /Fo"%OUT%\\" /Fe"%OUT%\ring_challenge_tests.exe" || exit /b 1

pushd "%ROOT%"
"%OUT%\ring_challenge_tests.exe"
set RESULT=%ERRORLEVEL%
popd
exit /b %RESULT%
