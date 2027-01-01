@echo off
cd /d "%~dp0"
set "QEMU=qemu-system-x86_64"
if exist "%ProgramFiles%\qemu\qemu-system-x86_64.exe" set "QEMU=%ProgramFiles%\qemu\qemu-system-x86_64.exe"
"%QEMU%" -m 256M -boot d -cdrom bricky.iso -drive file=fat:rw:disk,format=raw -audiodev dsound,id=snd -machine pcspk-audiodev=snd
if errorlevel 1 pause
