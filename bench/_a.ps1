Remove-Item C:\vroom\build\o*.s -ErrorAction SilentlyContinue
$s="C:\vroom\build\msvc-sysroot"
foreach ($jobsEnv in "ALL1", "IO1") {
$jobs = 1..64 | % { Start-Job -ArgumentList $_,$s,$jobsEnv -ScriptBlock { param($i,$s,$j)
  if ($j -eq "ALL1") { $env:VCC_THREADS = "1"; $env:VCC_JOBS = "1"; $env:VLEX_IO_THREADS = "1"; $env:VCC_NODC = "1" }; if ($j -eq "IO1") { $env:VLEX_IO_THREADS = "1" }
  cd C:\vroom\src\test\vcc
  & C:\vroom\build\msvc-cmake\vpp.exe -S -O2 --target=x86_64-linux-gnu -nostdinc -isystem C:\vroom\src\headers -isystem $s\res -isystem $s\usr\include\x86_64-linux-gnu -isystem $s\usr\include dead_after_inline_return.c -o C:\vroom\build\o$i.s 2>&1 | Out-Null } }
$jobs | Wait-Job | Out-Null
"VCC_JOBS='$jobsEnv': " + ((Get-ChildItem C:\vroom\build\o*.s | % { (Get-FileHash $_.FullName).Hash.Substring(0,6) } | Group-Object | % { "$($_.Count)x$($_.Name)" }) -join " ")
Remove-Item C:\vroom\build\o*.s
}
