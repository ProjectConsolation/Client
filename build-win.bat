@echo off
(
scripts\mksln.bat Debug
cmake --build .\build\ --target "SUQOS"
echo %cd%
)
