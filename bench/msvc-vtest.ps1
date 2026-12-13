# vtest.exe (built by vcc for x86_64-pc-windows-msvc, linked by vlink) on this Windows: it compiles each source in
# process (driver::job_run), links it in process (vlink's link.exe mode, ld::ld_main) and `vtest run` runs the images.
# C:\vtpack.tgz holds vtest.exe, libvccrt.a, src\*.cpp (the tests), libcxx\v1 and clanginc (headers of the target).
# (Jobs: 1; parallel jobs fail on Windows, doc/PLAN-msvc.md)
param([int]$Jobs = 1, [string]$Pack = 'C:\vtpack.tgz', [string]$Dir = 'C:\vt')
Remove-Item $Dir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $Dir | Out-Null
tar -xzf $Pack -C $Dir
if ($LASTEXITCODE -ne 0) { 'tar failed'; exit 1 }
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
$vars = cmd /c "`"$vcvars`" > nul && set"
if ($LASTEXITCODE -ne 0) { 'vcvars failed'; exit 1 }
$vars | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] } }
Set-Location $Dir
$inc = @("$Dir\libcxx\v1", "$Dir\clanginc") + ($env:INCLUDE -split ';' | Where-Object { $_ })
$flags = @('--target=x86_64-pc-windows-msvc', '-x', 'c++', '-std=gnu++23', '-w', '-O1') + ($inc | ForEach-Object { '-isystem'; $_ })
$sep = [char]0x1f
$lines = Get-ChildItem "$Dir\src" -Filter *.cpp | ForEach-Object { $f = @($_.BaseName, "$Dir\src") + $flags + $_.Name; $f -join $sep }
[IO.File]::WriteAllText("$Dir\manifest.txt", (($lines -join "`n") + "`n"))
$libs = 'msvcrt.lib', 'vcruntime.lib', 'ucrt.lib', 'kernel32.lib', 'oldnames.lib', 'legacy_stdio_definitions.lib', 'legacy_stdio_wide_specifiers.lib', "$Dir\libvccrt.a"
$linkArgs = $libs | ForEach-Object { '--link'; $_ }
$env:VTEST_TIMES = '1'
$sw = [Diagnostics.Stopwatch]::StartNew()
& "$Dir\vtest.exe" build "$Dir\manifest.txt" -d "$Dir\out" --msvc -j $Jobs @linkArgs
if ($LASTEXITCODE -ne 0) { "vtest build failed (exit $LASTEXITCODE)"; exit 1 }
"build: $($sw.Elapsed.TotalSeconds) s"
$st = @{}; Get-Content "$Dir\out\build.tsv" | ForEach-Object { $s = ($_ -split "`t")[1]; $st[$s] = 1 + $st[$s] }
"built tests: " + (($st.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" }) -join ' ')
$sw.Restart()
& "$Dir\vtest.exe" run -d "$Dir\out"
if ($LASTEXITCODE -ne 0) { "vtest run failed (exit $LASTEXITCODE)"; exit 1 }
"run: $($sw.Elapsed.TotalSeconds) s"
# why the others failed: the first line of each .err, counted
Get-ChildItem "$Dir\out" -Filter *.err | ForEach-Object { $l = Get-Content $_.FullName -TotalCount 1; if ($l) { ($l -replace '\S*\.(cpp|obj)\S*', 'FILE' -replace '\d+', 'N') } } | Group-Object | Sort-Object Count -Descending | Select-Object -First 8 | ForEach-Object { "{0,4}  {1}" -f $_.Count, $_.Name }
