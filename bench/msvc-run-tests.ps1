# Link and run every object of C:\runtests.tgz (compiled by vpp for x86_64-pc-windows-msvc) as a program with libvccrt.a,
# and compare its exit code with C:\run\expected.txt: "PASS name", "FAIL name exit N want M" or "LINK name".
# vcvars runs once (its environment is imported); the links run 8 at a time, the programs 8 at a time.
Remove-Item C:\run -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory C:\run | Out-Null
tar -xzf C:\runtests.tgz -C C:\run
Set-Location C:\run
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cmd /c "`"$vcvars`" > nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "Env:$($Matches[1])" -Value $Matches[2] } }
$want = @{}
foreach ($l in Get-Content C:\run\expected.txt) { $f = $l -split ' '; $want[$f[0]] = [int]$f[1] }
$libs = 'msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib oldnames.lib legacy_stdio_definitions.lib C:\vccself\msvc\libvccrt.a'
function Wait-Batch($batch) { foreach ($p in $batch) { $p.WaitForExit() } }
$batch = @()
foreach ($o in Get-ChildItem C:\run -Filter *.obj) {
    $n = $o.BaseName
    $batch += Start-Process -FilePath link.exe -ArgumentList "/nologo /OUT:$n.exe /SUBSYSTEM:CONSOLE $($o.FullName) $libs" -PassThru -NoNewWindow -RedirectStandardOutput "$n.log"
    if ($batch.Count -ge 8) { Wait-Batch $batch; $batch = @() }
}
Wait-Batch $batch
$batch = @(); $names = @()
foreach ($o in Get-ChildItem C:\run -Filter *.obj) {
    $n = $o.BaseName
    if (-not (Test-Path "$n.exe")) { "LINK  $n"; continue }
    $batch += Start-Process -FilePath ".\$n.exe" -PassThru -NoNewWindow -RedirectStandardOutput "$n.out" -RedirectStandardError "$n.err"
    $null = $batch[-1].Handle   # (keeps the exit code readable)
    $names += $n
    if ($batch.Count -ge 8) {
        Wait-Batch $batch
        for ($i = 0; $i -lt $batch.Count; $i++) { $c = $batch[$i].ExitCode; if ($c -eq $want[$names[$i]]) { "PASS  $($names[$i])" } else { "FAIL  $($names[$i]) exit $c want $($want[$names[$i]])" } }
        $batch = @(); $names = @()
    }
}
Wait-Batch $batch
for ($i = 0; $i -lt $batch.Count; $i++) { $c = $batch[$i].ExitCode; if ($c -eq $want[$names[$i]]) { "PASS  $($names[$i])" } else { "FAIL  $($names[$i]) exit $c want $($want[$names[$i]])" } }
