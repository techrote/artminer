@echo off
setlocal EnableExtensions
set "ROOT=%~dp0.."
for %%I in ("%ROOT%") do set "ROOT=%%~fI"
set "BUILD=%ROOT%\build\Release"
if not "%ARTMINER_BUILD_DIR%"=="" set "BUILD=%ARTMINER_BUILD_DIR%"
set "DIST=%ROOT%\dist"
set "NAME=ArtMiner-Discovery-001-win-x64"
set "STAGE=%DIST%\%NAME%"
set "ZIP=%DIST%\%NAME%.zip"
if not exist "%BUILD%\ArtMiner.exe" (
  echo ERROR: release executable missing at "%BUILD%\ArtMiner.exe"
  exit /b 2
)
if exist "%STAGE%" (
  echo ERROR: package destination exists. Move it aside before creating a fresh package.
  exit /b 3
)
if exist "%ZIP%" (
  echo ERROR: package ZIP exists. Existing evaluator packages are never overwritten.
  exit /b 3
)
mkdir "%STAGE%\recipes\examples" || exit /b 3
mkdir "%STAGE%\palettes" || exit /b 3
mkdir "%STAGE%\output" || exit /b 3
mkdir "%STAGE%\cache" || exit /b 3
mkdir "%STAGE%\docs" || exit /b 3
copy /y "%BUILD%\ArtMiner.exe" "%STAGE%\ArtMiner.exe" >nul || exit /b 4
copy /y "%ROOT%\README.md" "%STAGE%\README.md" >nul || exit /b 4
copy /y "%ROOT%\RAG.md" "%STAGE%\RAG.md" >nul || exit /b 4
copy /y "%ROOT%\scripts\000PLAY.bat" "%STAGE%\000PLAY.bat" >nul || exit /b 4
copy /y "%ROOT%\docs\artistic-discovery-001\OWNER-WORKFLOW.md" "%STAGE%\OWNER-WORKFLOW.md" >nul || exit /b 4
copy /y "%BUILD%\..\artminer-build-source.txt" "%STAGE%\SOURCE.txt" >nul || exit /b 4
xcopy /e /i /y "%ROOT%\examples\*" "%STAGE%\recipes\examples\" >nul
if errorlevel 1 exit /b 4
xcopy /e /i /y "%ROOT%\docs\*" "%STAGE%\docs\" >nul
if errorlevel 1 exit /b 4
"%STAGE%\ArtMiner.exe" --version || exit /b 5
"%STAGE%\ArtMiner.exe" --workspace "%STAGE%" --check-workspace || exit /b 5
"%STAGE%\ArtMiner.exe" recipe validate "%STAGE%\recipes\examples\am002-minimal.amr" || exit /b 5
set "SMOKE=%TEMP%\artminer-discovery-package-%RANDOM%-%RANDOM%"
mkdir "%SMOKE%" || exit /b 5
"%STAGE%\ArtMiner.exe" render "%STAGE%\recipes\examples\am002-minimal.amr" "%SMOKE%\baseline.png" || exit /b 5
"%STAGE%\ArtMiner.exe" discovery create "%STAGE%\recipes\examples\discovery\architectural-recursion.amr" "%SMOKE%\smoke.amd" 8 37 48 || exit /b 5
"%STAGE%\ArtMiner.exe" discovery run "%SMOKE%\smoke.amd" 2 || exit /b 5
"%STAGE%\ArtMiner.exe" discovery replay "%SMOKE%\smoke.amd" all --pixels || exit /b 5
"%STAGE%\ArtMiner.exe" discovery save "%SMOKE%\smoke.amd" 7 "%SMOKE%\selected" || exit /b 5
"%STAGE%\ArtMiner.exe" recipe validate "%SMOKE%\selected\specimen.amr" || exit /b 5
if not exist "%SMOKE%\selected\selected.aml" exit /b 5
if not exist "%SMOKE%\selected\REPRODUCE.txt" exit /b 5
"%STAGE%\ArtMiner.exe" export still "%SMOKE%\selected\sampled.amr" "%SMOKE%\sampled-export" png || exit /b 5
rmdir /s /q "%SMOKE%"
powershell -NoLogo -NoProfile -NonInteractive -Command ^
  "$ErrorActionPreference='Stop'; Compress-Archive -Path '%STAGE%' -DestinationPath '%ZIP%' -CompressionLevel Optimal"
if errorlevel 1 exit /b 6
echo Packaged %STAGE%
echo Archived  %ZIP%
exit /b 0
