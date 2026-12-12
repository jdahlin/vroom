# bench/msvc-cmake.sh 'C:\vroom\bench\msvc-pp.ps1 FILE LINE...': vpp.exe -E for the MSVC target, same flags as msvc-self.ps1
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
$envs = cmd /c "`"$vcvars`" > nul && set"
foreach ($l in $envs) { if ($l -match '^(INCLUDE|LIB)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] } }
$inc = @()
foreach ($d in ($env:INCLUDE -split ';')) { if ($d) { $inc += "-isystem"; $inc += $d } }
Set-Location C:\vroom\src
& C:\vroom\build\msvc-cmake\vpp.exe --target=x86_64-pc-windows-msvc -x c++ -std=gnu++23 -E -P -I include -I include/host-windows -I C:\vroom\build\msvc-cmake\generated\include -I . @inc $args[0] 2>&1 | Select-String -Pattern $args[1] -Context 3,0 | Select-Object -First 12 | Out-String
