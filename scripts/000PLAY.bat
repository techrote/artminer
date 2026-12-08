@echo off
setlocal EnableExtensions
if "%~1"=="" (
  start "ArtMiner Discovery" "%~dp0ArtMiner.exe" --open "%~dp0recipes\examples\discovery\architectural-recursion.amr"
) else (
  start "ArtMiner Discovery" "%~dp0ArtMiner.exe" %*
)
exit /b 0
