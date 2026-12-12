# Build vpp.exe with MSVC through CMake (src/msvc.cmake), in the Windows VM; then run the arguments as a command.
robocopy Z:\src C:\vroom\src /MIR /XD test /NFL /NDL /NJH /NP /MT:16 | Out-Null
robocopy Z:\src\test\vcc C:\vroom\src\test\vcc /MIR /NFL /NDL /NJH /NP | Out-Null
if (Test-Path C:\vroom\src\test\vcc\once_sym.h) { Remove-Item C:\vroom\src\test\vcc\once_sym.h -Force }
cmd /c "mklink C:\vroom\src\test\vcc\once_sym.h once_inc.h" | Out-Null
robocopy Z:\src\test\vir C:\vroom\src\test\vir /MIR /NFL /NDL /NJH /NP | Out-Null
robocopy Z:\src\test\vas-obj C:\vroom\src\test\vas-obj /MIR /NFL /NDL /NJH /NP | Out-Null
robocopy Z:\src\test\cxx\run C:\vroom\src\test\cxx\run /MIR /NFL /NDL /NJH /NP /MT:16 | Out-Null
robocopy Z:\src\test\rt C:\vroom\src\test\rt /MIR /NFL /NDL /NJH /NP | Out-Null
robocopy Z:\src\test\diag C:\vroom\src\test\diag /MIR /NFL /NDL /NJH /NP | Out-Null
robocopy Z:\bench C:\vroom\bench /MIR /NFL /NDL /NJH /NP | Out-Null
if (Test-Path Z:\build\msvc-sysroot) { robocopy Z:\build\msvc-sysroot C:\vroom\build\msvc-sysroot /MIR /NFL /NDL /NJH /NP /MT:16 | Out-Null }
Get-ChildItem Z:\build\msvc-same*-ref.json | ForEach-Object { Copy-Item $_.FullName C:\vroom\build\ -Force }
Set-Location C:\vroom
$env:PATH = "C:\tools\cmake-3.31.6-windows-x86_64\bin;C:\tools\ninja;$env:PATH"
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
$configure = ""
if (-not (Test-Path build\msvc-cmake\build.ninja)) { $configure = "cmake -S src -B build\msvc-cmake -G Ninja > nul 2>&1 && " }
cmd /c "`"$vcvars`" > nul && $configure cmake --build build\msvc-cmake -- -k 0 > build\msvc-cmake.log 2>&1"
Select-String -Path build\msvc-cmake.log -Pattern 'error C|FAILED|LNK' | Select-Object -First 60 | ForEach-Object { $_.Line }
if ($args) { Invoke-Expression ($args -join ' ') }
