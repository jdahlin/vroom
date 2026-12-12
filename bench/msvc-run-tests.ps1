# Link and run every object of C:\runtests.tgz (compiled by vpp for x86_64-pc-windows-msvc) as a program with libvccrt.a:
# one line per test, "PASS name", "FAIL name exit N" or "LINK name".
Remove-Item C:\run -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory C:\run | Out-Null
tar -xzf C:\runtests.tgz -C C:\run
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
Set-Location C:\run
$want = @{}
foreach ($l in Get-Content C:\run\expected.txt) { $f = $l -split ' '; $want[$f[0]] = [int]$f[1] }
foreach ($o in Get-ChildItem C:\run -Filter *.obj) {
    $n = $o.BaseName
    cmd /c "`"$vcvars`" > nul && link /nologo /OUT:$n.exe /SUBSYSTEM:CONSOLE $($o.FullName) msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib oldnames.lib legacy_stdio_definitions.lib C:\vccself\msvc\libvccrt.a > $n.log 2>&1"
    if (-not (Test-Path "$n.exe")) { "LINK  $n"; continue }
    $p = Start-Process -FilePath ".\$n.exe" -PassThru -NoNewWindow -Wait -RedirectStandardOutput NUL -RedirectStandardError "$n.err"
    if ($p.ExitCode -eq $want[$n]) { "PASS  $n" } else { "FAIL  $n exit $($p.ExitCode) want $($want[$n])" }
}
