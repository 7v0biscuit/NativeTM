@echo off
rem Starts the NativeTM server and playit.gg. Players can connect once the
rem window says ONLINE; closing it takes the server offline.
title NativeTM server
cd /d "%~dp0"
if not exist nativetm-server.exe (
  echo Unzip the whole NativeTM download first, then open Start-Server in its server folder.
  pause
  exit /b 1
)
nativetm-server.exe
pause
