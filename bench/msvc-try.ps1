# bench/msvc-cmake.sh 'C:\vroom\bench\msvc-try.ps1 FILE [flags]': v++.exe -fsyntax-only for the MSVC target on a file under C:\vroom\src (or a path), MSVC headers from vcvars
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
$envs = cmd /c "`"$vcvars`" > nul && set"
foreach ($l in $envs) { if ($l -match '^(INCLUDE|LIB)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] } }
$inc = @()
foreach ($d in ($env:INCLUDE -split ';')) { if ($d) { $inc += "-isystem"; $inc += $d } }
Set-Location C:\vroom\src
& C:\vroom\build\msvc-cmake\v++.exe --target=x86_64-pc-windows-msvc -x c++ -std=gnu++23 -fsyntax-only @inc @args 2>&1 | Select-Object -First 4 | Out-String
