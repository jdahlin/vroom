# Compile vcc's own sources with v++.exe for x86_64-pc-windows-msvc (the MSVC headers of vcvars64's INCLUDE),
# in the Windows VM: src/scripts/msvc-cmake.sh 'C:\vroom\src\scripts\msvc-self.ps1 SOURCE...'  (paths relative to src)
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
$envs = cmd /c "`"$vcvars`" > nul && set"
foreach ($l in $envs) { if ($l -match '^(INCLUDE|LIB)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] } }
$inc = @()
foreach ($d in ($env:INCLUDE -split ';')) { if ($d) { $inc += "-isystem"; $inc += $d } }
New-Item -ItemType Directory -Force C:\vroom\build\msvc-self | Out-Null
Set-Location C:\vroom\src
foreach ($f in $args) {
    $o = "C:\vroom\build\msvc-self\" + ($f -replace '[\\/]', '_') + ".obj"
    $r = & C:\vroom\build\msvc-cmake\v++.exe --target=x86_64-pc-windows-msvc -x c++ -std=gnu++23 -fno-exceptions -fno-rtti -O1 -I include -I include/host-windows -I C:\vroom\build\msvc-cmake\generated\include -I . -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_CRT_SECURE_NO_WARNINGS @inc -c $f -o $o 2>&1 | Select-Object -First 3
    "$f`t$(if ($r) { ($r -join ' ') } else { 'OK' })"
}
