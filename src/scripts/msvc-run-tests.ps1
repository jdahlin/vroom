# -Work/-Archive/-Self/-Root: where the programs are built, the archive, the linked vxx-self.exe and its libvccrt.a
# directory, the tree holding the sources and build/msvc-* headers (the VM's defaults: C:\run, Z:\).
# -Oracle: expected.txt is not in the archive; clang++ for x86_64-pc-windows-msvc -O2 on this machine builds
# and runs each source, its exit code is the expectation (a source it does not build is SKIP, not run).
param([switch]$Compile, [switch]$Oracle, [string]$Work = 'C:\run', [string]$Archive = 'C:\runtests.tgz',
      [string]$Self = 'C:\vccself', [string]$Root = 'Z:\', [int]$Width = 16)
. "$PSScriptRoot\msvc-common.ps1"
# an argument of ProcessStartInfo.Arguments with spaces in it needs quotes
function Q($p) { return '"' + $p + '"' }
# Link and run every object of C:\runtests.tgz (compiled by v++ for x86_64-pc-windows-msvc) as a program with libvccrt.a,
# and compare its exit code with C:\run\expected.txt: "PASS name", "FAIL name exit N want M" or "LINK name".
# vcvars runs once (its environment is imported); the links run 8 at a time, the programs 8 at a time.
Remove-Item $Work -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $Work | Out-Null
& $Tar -xzf $Archive -C $Work
Set-Location $Work
Import-Vcvars
$Root = $Root.TrimEnd('\', '/')
$libs = "msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib oldnames.lib legacy_stdio_definitions.lib $(Q "$Self\msvc\libvccrt.a")"
# a rolling pool of $Width processes: a new one starts as soon as one ends
$width = $Width
$clock = [Diagnostics.Stopwatch]::StartNew()
function Start-Pool($jobs) {
    $running = [System.Collections.Generic.List[object]]::new()
    $done = @()
    foreach ($j in $jobs) {
        while ($running.Count -ge $width) {
            $finished = $running | Where-Object { $_.Process.HasExited } | Select-Object -First 1
            if ($finished) { $running.Remove($finished) | Out-Null; $done += $finished } else { Start-Sleep -Milliseconds 5 }
        }
        $psi = [System.Diagnostics.ProcessStartInfo]::new($j.File, $j.Arguments)
        $psi.UseShellExecute = $false; $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true; $psi.CreateNoWindow = $true; $psi.WorkingDirectory = $Work; if ($j.Dir) { $psi.WorkingDirectory = $j.Dir }
        $p = [System.Diagnostics.Process]::Start($psi)
        $out = $p.StandardOutput.ReadToEndAsync(); $err = $p.StandardError.ReadToEndAsync()
        $running.Add(@{ Name = $j.Name; Process = $p; Err = $err; Out = $out })
    }
    foreach ($r in $running) { $r.Process.WaitForExit(); $done += $r }
    $done
}
$clock = [Diagnostics.Stopwatch]::StartNew()
$want = @{}
if (-not $Oracle) { foreach ($l in Get-Content $Work\expected.txt) { $f = $l -split ' '; $want[$f[0]] = [int]$f[1] } }
if ($Oracle) {
    # the oracle: clang++ for the same target builds and runs each source (the MSVC STL, no libc++)
    $clangxx = (Get-Command clang++.exe).Source
    New-Item -ItemType Directory $Work\oracle | Out-Null
    $jobs = Get-Content $Work\sources.txt | ForEach-Object { $f = $_ -split ' '
        $extra = ''; if ($f.Length -gt 2) { $extra = $f[2..($f.Length-1)] -join ' ' }
        @{ Name = $f[0]; File = $clangxx; Dir = $Root; Arguments = "--target=x86_64-pc-windows-msvc -O2 -w -std=gnu++23 $extra $(Q "$Root/$($f[1])") -o $(Q "$Work\oracle\$($f[0]).exe")" } }
    $null = Start-Pool $jobs
    "TIME oracle-compile $($clock.Elapsed.TotalSeconds)"; $clock.Restart()
    $built = @($jobs | Where-Object { Test-Path "$Work\oracle\$($_.Name).exe" })
    foreach ($j in $jobs) { if (-not (Test-Path "$Work\oracle\$($j.Name).exe")) { "SKIP  $($j.Name)" } }
    $oran = Start-Pool ($built | ForEach-Object { @{ Name = $_.Name; File = "$Work\oracle\$($_.Name).exe"; Arguments = ""; Dir = $Work } })
    foreach ($r in $oran) { $want[$r.Name] = [int]$r.Process.ExitCode }
    if ($want.Count -eq 0) { [Console]::Error.WriteLine("the oracle built and ran no source"); exit 1 }
    "TIME oracle-run $($clock.Elapsed.TotalSeconds)"; $clock.Restart()
    # only what the oracle built is compiled by vcc and compared
    $kept = @(Get-Content $Work\sources.txt | Where-Object { $want.ContainsKey(($_ -split ' ')[0]) })
    Set-Content $Work\sources.txt $kept
}
if ($Compile) {
    # compile on Windows: vxx-self.exe (vcc built for this target, linked by link.exe) on the sources of the share
    $inc = @("$Root/build/msvc-libcxx/v1", "$Root/build/msvc-clang-include") + (Get-ChildItem "$Root/build/msvc-win" -Directory | Sort-Object { [int]$_.Name } | ForEach-Object { "$Root/build/msvc-win/$($_.Name)" })
    $flags = '--target=x86_64-pc-windows-msvc -std=gnu++23 -w -O1 -x c++ -c ' + (($inc | ForEach-Object { "-isystem $(Q $_)" }) -join ' ')
    $compiled = Start-Pool (Get-Content $Work\sources.txt | ForEach-Object { $f = $_ -split ' '; @{ Name = $f[0]; Dir = $Root; File = "$Self\vxx-self.exe"; Arguments = "$flags $($f[2..($f.Length-1)] -join ' ') $(Q "$Root/$($f[1])") -o $(Q "$Work\$($f[0]).obj")" } })
    # a compile that failed is run once more, alone: a header read as cut short on the share (an
    # "unterminated conditional directive" in a file that is whole) passes, a real refusal fails again
    $again = @($compiled | Where-Object { -not (Test-Path "$Work\$($_.Name).obj") -or (Get-Item "$Work\$($_.Name).obj").Length -le 252 } | ForEach-Object { $c = $_; (Get-Content $Work\sources.txt | ForEach-Object { $f = $_ -split ' '; if ($f[0] -eq $c.Name) { @{ Name = $f[0]; Dir = $Root; File = "$Self\vxx-self.exe"; Arguments = "$flags $($f[2..($f.Length-1)] -join ' ') $(Q "$Root/$($f[1])") -o $(Q "$Work\$($f[0]).obj")" } } }) })
    foreach ($j in $again) { [Console]::Error.WriteLine("retry compile $($j.Name)") }
    if ($again.Count) { $second = Start-Pool $again; $compiled = @($compiled | Where-Object { $again.Name -notcontains $_.Name }) + $second }
    # (a source read cut short on the share gives a valid, empty object: 252 bytes, no main; still empty
    # after the retry, it did not compile)
    $emptied = @{}
    foreach ($j in $again) { $f = "$Work\$($j.Name).obj"; if ((Test-Path $f) -and (Get-Item $f).Length -le 252) { Remove-Item $f; $emptied[$j.Name] = $true } }
    "TIME compile $($clock.Elapsed.TotalSeconds)"; $clock.Restart()
    # a source that produced no object did not compile: say so (it is not a pass)
    $why = @{}
    foreach ($c in $compiled) { $why[$c.Name] = "exit $($c.Process.ExitCode) " + (($c.Err.Result -split "`n" | Select-Object -First 1) -replace '\s+$', '') }
    foreach ($l in Get-Content $Work\sources.txt) { $nm = ($l -split ' ')[0]; if (-not (Test-Path "$Work\$nm.obj")) {
        # only the compiler's own refusal (exit 1) is COMPILE, what a known gap may list: an emptied
        # read of the source or a crash is reported as such, and counts as unexpected
        $token = 'COMPILE'
        if ($emptied[$nm]) { $token = 'EMPTY' } elseif ($compiled | Where-Object { $_.Name -eq $nm -and $_.Process.ExitCode -ne 1 }) { $token = 'CRASH' }
        "$token  $nm" ; [Console]::Error.WriteLine("compile $nm : $($why[$nm])")
        if ($token -eq 'CRASH') { foreach ($c in ($compiled | Where-Object { $_.Name -eq $nm })) { foreach ($e in (($c.Err.Result -split "`n") | Select-Object -First 12)) { [Console]::Error.WriteLine("  $nm | $($e.TrimEnd())") } } } } }
}
$objs = Get-ChildItem $Work -Filter *.obj
$linked = Start-Pool ($objs | ForEach-Object { @{ Name = $_.BaseName; File = (Get-Command link.exe).Source; Arguments = "/nologo /OUT:$($_.BaseName).exe /SUBSYSTEM:CONSOLE $(Q $_.FullName) $libs" } })
"TIME link $($clock.Elapsed.TotalSeconds)"; $clock.Restart()
# a link that failed is run once more (the pool's parallel links sometimes lose one)
$relink = @($objs | Where-Object { -not (Test-Path "$($_.BaseName).exe") } | ForEach-Object { @{ Name = $_.BaseName; File = (Get-Command link.exe).Source; Arguments = "/nologo /OUT:$($_.BaseName).exe /SUBSYSTEM:CONSOLE $(Q $_.FullName) $libs" } })
foreach ($j in $relink) { [Console]::Error.WriteLine("retry link $($j.Name)") }
if ($relink.Count) {
    foreach ($r in (Start-Pool $relink)) { if (-not (Test-Path "$($r.Name).exe")) { [Console]::Error.WriteLine("link $($r.Name) : exit $($r.Process.ExitCode) " + (($r.Out.Result -split "`n" | Where-Object { $_ -match 'error|LNK' } | Select-Object -First 1) -replace '\s+$', '')) } }
}
$runnable = @()
foreach ($o in $objs) { if (Test-Path "$($o.BaseName).exe") { $runnable += $o.BaseName } else { "LINK  $($o.BaseName)" } }
$ran = Start-Pool ($runnable | ForEach-Object { @{ Name = $_; File = "$Work\$_.exe"; Arguments = "" } })
# abort() is exit 3 under MinGW and 0xC0000409 (fast fail) under the MSVC CRT
foreach ($r in $ran) {
    $c = $r.Process.ExitCode
    $w = $want[$r.Name]
    if ($null -eq $w) { "FAIL  $($r.Name) exit $c want (none)"; continue }
    # the oracle on this machine gives the full Windows exit code; the Wine oracle's is the low byte (and abort() is exit 3 there)
    if ($Oracle) { $same = ($c -eq $w) } else { $same = (($c -band 255) -eq ($w -band 255)) -or ($c -eq -1073740791 -and $w -eq 3) }
    if ($same) { "PASS  $($r.Name)" } else { "FAIL  $($r.Name) exit $c want $w" }
}
"TIME run $($clock.Elapsed.TotalSeconds)"
exit 0
