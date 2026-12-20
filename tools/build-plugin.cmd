@echo off
rem Build ImGuiVRHelper (and optionally the unit tests) from any directory.
rem
rem WHY THIS EXISTS: `xmake` resolves its project directory from the git root,
rem not from the current directory. For a worktree nested inside the repo --
rem the usual `<repo>\.worktrees\<name>` layout -- that means xmake silently
rem builds the PARENT checkout: the build "succeeds", but every source file,
rem test and output binary belongs to the wrong tree, and new source files are
rem never compiled at all. It looks like your changes had no effect because
rem they were never built. Keep worktrees outside the repo (for example
rem `F:\Worktrees\<name>`), and use this script so the working directory,
rem project directory and toolchain are always the ones you mean.
rem
rem Usage:  tools\build-plugin.cmd [tests]
rem         tests  build and run ImGuiVRHelperTests as well

setlocal enabledelayedexpansion

rem 0) Refuse to build when an ANCESTOR directory owns an xmake.lua. That is
rem    the exact condition under which xmake climbs to the wrong project: for a
rem    worktree at <repo>\.worktrees\<name> the ancestor <repo>\xmake.lua wins
rem    and the build silently produces the parent tree's binary, with your new
rem    files never compiled at all. Failing here is far cheaper than debugging
rem    a build that "succeeds" against code you did not write.
echo [build] project directory: %CD%
set "PROBE=%CD%"
:check_ancestors
for %%I in ("!PROBE!\..") do set "UP=%%~fI"
if /i "!UP!"=="!PROBE!" goto :ancestors_ok
if exist "!UP!\xmake.lua" (
	echo.
	echo [build] ERROR: a parent directory owns an xmake.lua:
	echo            !UP!\xmake.lua
	echo [build] xmake resolves its project from the git root, so it would build
	echo [build] THAT tree instead of this one. Move this worktree outside the
	echo [build] repo -- for example F:\Worktrees\my-branch -- and retry.
	echo.
	exit /b 1
)
set "PROBE=!UP!"
goto :check_ancestors
:ancestors_ok

rem 1) cmd.exe searches the current directory for executables before PATH. Under
rem    a parent process that sets NoDefaultCurrentDirectoryInExePath, xmake's own
rem    `CompileShaders.cmd` shader-compile step fails with "not recognized" and
rem    the shaders come out empty. Clearing it makes behaviour identical whether
rem    or not the caller set it.
set "NoDefaultCurrentDirectoryInExePath="

rem 2) The VS environment provides cl.exe/link.exe and the Windows SDK.
call "F:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
	echo [build] failed to initialize the Visual Studio environment & exit /b 1
)

rem 3) A shell that exports these makes xmake try to DEPLOY mid-build, which
rem    fails when the game holds the DLL and hides real compile errors.
set SkyrimVRPath=
set SkyrimVRPluginTargets=
set SkyrimPluginTargets=
set CompiledPluginsPath=

set "XMAKE=C:\Users\Alan\xmake\xmake.exe"
if not exist "%XMAKE%" set "XMAKE=xmake"

echo [build] configuring
"%XMAKE%" f -y -p windows -a x64 --vs=2022 --mode=releasedbg
if errorlevel 1 exit /b 1

echo [build] building ImGuiVRHelper
"%XMAKE%" build ImGuiVRHelper
if errorlevel 1 exit /b 1

if /i not "%~1"=="tests" goto :done

rem The test target sets set_default(false), so a plain `xmake build` skips it.
echo [build] building ImGuiVRHelperTests
"%XMAKE%" build ImGuiVRHelperTests
if errorlevel 1 exit /b 1

echo [build] running tests
build\windows\x64\releasedbg\ImGuiVRHelperTests.exe
if errorlevel 1 exit /b 1

:done
echo [build] OK - build\windows\x64\releasedbg\imgui-vr-helper.dll
endlocal
