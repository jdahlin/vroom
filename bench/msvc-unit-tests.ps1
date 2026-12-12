# Link and run each unit test (src/test/common, src/test/port) compiled by vpp for x86_64-pc-windows-msvc
# (bench/msvc-unit-tests.py puts the objects in C:\vccut.tgz): NAME-test.*.obj plus lib_*.obj, libvccrt.a.
Remove-Item C:\vccut -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory C:\vccut | Out-Null
tar -xzf C:\vccut.tgz -C C:\vccut
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
Set-Location C:\vccut
$libs = 'msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib user32.lib advapi32.lib ws2_32.lib oldnames.lib shell32.lib ole32.lib dbghelp.lib C:\vccut\libvccrt.a'
$lib = (Get-ChildItem C:\vccut -Filter lib_*.obj | ForEach-Object { $_.FullName }) -join ' '
foreach ($t in Get-ChildItem C:\vccut -Filter *-test.*.obj) {
    $name = $t.Name -replace '\.(c|cpp)\.obj$', ''
    cmd /c "`"$vcvars`" > nul && link /nologo /OUT:$name.exe /SUBSYSTEM:CONSOLE $($t.FullName) $lib $libs > $name.link.log 2>&1"
    if (-not (Test-Path "$name.exe")) {
        "LINK  $name"
        Get-Content "$name.link.log" -TotalCount 4
        continue
    }
    $out = & ".\$name.exe" 2>&1
    if ($LASTEXITCODE -eq 0) { "PASS  $name" } else { "FAIL  $name (exit $LASTEXITCODE)"; $out | Select-Object -First 6 }
}
