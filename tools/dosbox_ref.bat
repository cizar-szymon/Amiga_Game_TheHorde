@echo off
rem Starts the original CD version of The Horde in DOSBox (reference for the port).
rem Run from the repository root. The CD image in private\ is only read.
cd /d "%~dp0\.."
"private\gra\DOSBOX\DOSBox.exe" -conf tools\dosbox_ref.conf -noconsole
