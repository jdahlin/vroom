# bench/msvc-cmake.sh 'C:\vroom\bench\msvc-show.ps1 HEADER FIRST COUNT': lines of an SDK header
$a = $args
Get-ChildItem -Recurse "C:\Program Files (x86)\Windows Kits\10\include\10.0.26100.0\ucrt\$($a[0])" | Select-Object -First 1 | ForEach-Object { Get-Content $_.FullName | Select-Object -Skip ([int]$a[1] - 1) -First ([int]$a[2]) }
