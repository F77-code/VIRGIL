@echo off
setlocal
rem Run from the guest directory containing the instrumented EXE and release DLL.
set "tools=%~1"
if not defined tools set "tools=.\llvm"
if not exist "%tools%\llvm-cov.exe" exit /b 2
if not exist "%tools%\llvm-profdata.exe" exit /b 2
if not exist VIRGIL-Coverage.exe exit /b 2
if not exist VIRGIL.vst3 exit /b 2
set "run=profile-%RANDOM%-%RANDOM%"
mkdir "%run%" || exit /b 2
set "failed=0"
for %%s in (core plugin ara rates playback melodyne melodyne-rates reconnect) do call :suite %%s
"%tools%\llvm-profdata.exe" merge -sparse "%run%" -o "%run%\sum.profdata" || exit /b 2
set "exclude=(tests/|build-cross/|JUCE-8.0.12/|ara22/|llvm/)"
"%tools%\llvm-cov.exe" report VIRGIL-Coverage.exe -instr-profile="%run%\sum.profdata" -ignore-filename-regex="%exclude%" || exit /b 2
"%tools%\llvm-cov.exe" export VIRGIL-Coverage.exe -instr-profile="%run%\sum.profdata" -ignore-filename-regex="%exclude%" -summary-only > "%run%\summary.json" || exit /b 2
if not "%failed%"=="0" exit /b 1
powershell.exe -NoProfile -NonInteractive -Command "$ErrorActionPreference='Stop'; $s=(Get-Content -Raw '%run%\summary.json' | ConvertFrom-Json).data[0]; $t=$s.totals; foreach($v in @($t.lines,$t.branches)){if(!$v.count -or $v.covered*100 -le $v.count*95){throw 'Required: more than 95 percent lines and branches'}}; 'PASS coverage'"
exit /b %errorlevel%

:suite
set "LLVM_PROFILE_FILE=%run%\%1.profraw"
VIRGIL-Coverage.exe --%1 --batch
if not "%errorlevel%"=="0" set "failed=1"
if not exist "%LLVM_PROFILE_FILE%" set "failed=1"
exit /b
