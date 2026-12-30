@echo off
rem Opens the app. The small black window in the taskbar belongs to it and closes together with the app.
start "Hazey Standalone Loader" /min powershell -NoProfile -STA -ExecutionPolicy Bypass -File "%~dp0files\start.ps1"
