# Prints vcvars64's INCLUDE directories, one per line (bench/msvc-export-headers.sh copies them to build/msvc-win/N).
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
$envs = cmd /c "`"$vcvars`" > nul && set"
foreach ($l in $envs) { if ($l -match '^INCLUDE=(.*)$') { ($Matches[1] -split ';') | Where-Object { $_ } } }
