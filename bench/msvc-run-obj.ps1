# Link the MSVC-target objects C:\run\*.obj with libvccrt.a (C:\vccself\msvc) and run each as NAME.exe: prints the output and exit code.
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
Set-Location C:\run
foreach ($o in Get-ChildItem C:\run -Filter *.obj) {
    $n = $o.BaseName
    cmd /c "`"$vcvars`" > nul && link /nologo /OUT:$n.exe $($o.FullName) msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib oldnames.lib legacy_stdio_definitions.lib C:\vccself\msvc\libvccrt.a > $n.log 2>&1"
    if (-not (Test-Path "$n.exe")) { "${n}: LINK FAILED"; Get-Content "$n.log" -TotalCount 3; continue }
    $out = & ".\$n.exe" 2>&1
    "{0}: exit {1}: {2}" -f $n, $LASTEXITCODE, ($out -join ' ')
}
