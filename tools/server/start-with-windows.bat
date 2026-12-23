@echo off
rem Runs the NativeTM server whenever this PC is on, without a window and
rem before anyone signs in to Windows. Double-click it in the server's folder.
rem   start-with-windows.bat remove     stops it and turns that off again
setlocal
set TASK=NativeTM server
set EXE=%~dp0nativetm-server.exe
net session >nul 2>&1
if errorlevel 1 (
  if "%~1"=="" (powershell -NoProfile -Command "Start-Process -Verb RunAs -FilePath '%~f0'") else (powershell -NoProfile -Command "Start-Process -Verb RunAs -FilePath '%~f0' -ArgumentList '%~1'")
  exit /b
)
if /i "%~1"=="remove" (
  schtasks /end /tn "%TASK%" >nul 2>&1
  schtasks /delete /tn "%TASK%" /f >nul 2>&1
  taskkill /im nativetm-server.exe /f >nul 2>&1
  echo The NativeTM server no longer starts with this PC.
  goto done
)
if not exist "%EXE%" (
  echo nativetm-server.exe has to be in the same folder as this file.
  goto failed
)
taskkill /im nativetm-server.exe /f >nul 2>&1
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$a = New-ScheduledTaskAction -Execute $env:EXE -WorkingDirectory (Split-Path $env:EXE);" ^
  "$t = New-ScheduledTaskTrigger -AtStartup;" ^
  "$s = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) -ExecutionTimeLimit ([TimeSpan]::Zero);" ^
  "Register-ScheduledTask -TaskName $env:TASK -Action $a -Trigger $t -Settings $s -User SYSTEM -RunLevel Highest -Force -ErrorAction Stop | Out-Null;" ^
  "Start-ScheduledTask -TaskName $env:TASK -ErrorAction Stop"
if errorlevel 1 goto failed
echo The NativeTM server is running, and starts with this PC from now on.
echo There is no window: Task Scheduler lists it as "%TASK%".
:done
if "%NATIVETM_NO_PAUSE%"=="" pause
exit /b 0
:failed
echo It didn't work.
if "%NATIVETM_NO_PAUSE%"=="" pause
exit /b 1
