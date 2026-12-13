param([switch]$Compile)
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
# a rolling pool of $width processes: a new one starts as soon as one ends
$width = 16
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
        $psi.UseShellExecute = $false; $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true; $psi.CreateNoWindow = $true; $psi.WorkingDirectory = "C:\run"; if ($j.Dir) { $psi.WorkingDirectory = $j.Dir }
        $p = [System.Diagnostics.Process]::Start($psi)
        $out = $p.StandardOutput.ReadToEndAsync(); $err = $p.StandardError.ReadToEndAsync()
        $running.Add(@{ Name = $j.Name; Process = $p; Err = $err; Out = $out })
    }
    foreach ($r in $running) { $r.Process.WaitForExit(); $done += $r }
    $done
}
$clock = [Diagnostics.Stopwatch]::StartNew()
if ($Compile) {
    # compile on Windows: vpp-self.exe (vcc built for this target, linked by link.exe) on the sources of the share
    $inc = @('Z:/build/msvc-libcxx/v1', 'Z:/build/msvc-clang-include') + (0..4 | ForEach-Object { "Z:/build/msvc-win/$_" })
    $flags = '--target=x86_64-pc-windows-msvc -std=gnu++23 -w -O1 -x c++ -c ' + (($inc | ForEach-Object { "-isystem $_" }) -join ' ')
    $compiled = Start-Pool (Get-Content C:\run\sources.txt | ForEach-Object { $f = $_ -split ' '; @{ Name = $f[0]; Dir = 'Z:\'; File = 'C:\vccself\vpp-self.exe'; Arguments = "$flags $($f[2..($f.Length-1)] -join ' ') Z:/$($f[1]) -o C:\run\$($f[0]).obj" } })
    # a compile that failed is run once more, alone: a header read as cut short on the share (an
    # "unterminated conditional directive" in a file that is whole) passes, a real refusal fails again
    $again = @($compiled | Where-Object { -not (Test-Path "C:\run\$($_.Name).obj") -or (Get-Item "C:\run\$($_.Name).obj").Length -le 252 } | ForEach-Object { $c = $_; (Get-Content C:\run\sources.txt | ForEach-Object { $f = $_ -split ' '; if ($f[0] -eq $c.Name) { @{ Name = $f[0]; Dir = 'Z:\'; File = 'C:\vccself\vpp-self.exe'; Arguments = "$flags $($f[2..($f.Length-1)] -join ' ') Z:/$($f[1]) -o C:\run\$($f[0]).obj" } } }) })
    foreach ($j in $again) { [Console]::Error.WriteLine("retry compile $($j.Name)") }
    if ($again.Count) { $second = Start-Pool $again; $compiled = @($compiled | Where-Object { $again.Name -notcontains $_.Name }) + $second }
    # (a source read cut short on the share gives a valid, empty object: 252 bytes, no main; still empty
    # after the retry, it did not compile)
    $emptied = @{}
    foreach ($j in $again) { $f = "C:\run\$($j.Name).obj"; if ((Test-Path $f) -and (Get-Item $f).Length -le 252) { Remove-Item $f; $emptied[$j.Name] = $true } }
    "TIME compile $($clock.Elapsed.TotalSeconds)"; $clock.Restart()
    # a source that produced no object did not compile: say so (it is not a pass)
    $why = @{}
    foreach ($c in $compiled) { $why[$c.Name] = "exit $($c.Process.ExitCode) " + (($c.Err.Result -split "`n" | Select-Object -First 1) -replace '\s+$', '') }
    foreach ($l in Get-Content C:\run\sources.txt) { $nm = ($l -split ' ')[0]; if (-not (Test-Path "C:\run\$nm.obj")) {
        # only the compiler's own refusal (exit 1) is COMPILE, what a known gap may list: an emptied
        # read of the source or a crash is reported as such, and counts as unexpected
        $token = 'COMPILE'
        if ($emptied[$nm]) { $token = 'EMPTY' } elseif ($compiled | Where-Object { $_.Name -eq $nm -and $_.Process.ExitCode -ne 1 }) { $token = 'CRASH' }
        "$token  $nm" ; [Console]::Error.WriteLine("compile $nm : $($why[$nm])") } }
}
$objs = Get-ChildItem C:\run -Filter *.obj
$linked = Start-Pool ($objs | ForEach-Object { @{ Name = $_.BaseName; File = (Get-Command link.exe).Source; Arguments = "/nologo /OUT:$($_.BaseName).exe /SUBSYSTEM:CONSOLE $($_.FullName) $libs" } })
"TIME link $($clock.Elapsed.TotalSeconds)"; $clock.Restart()
# a link that failed is run once more (the pool's parallel links sometimes lose one)
$relink = @($objs | Where-Object { -not (Test-Path "$($_.BaseName).exe") } | ForEach-Object { @{ Name = $_.BaseName; File = (Get-Command link.exe).Source; Arguments = "/nologo /OUT:$($_.BaseName).exe /SUBSYSTEM:CONSOLE $($_.FullName) $libs" } })
foreach ($j in $relink) { [Console]::Error.WriteLine("retry link $($j.Name)") }
if ($relink.Count) {
    foreach ($r in (Start-Pool $relink)) { if (-not (Test-Path "$($r.Name).exe")) { [Console]::Error.WriteLine("link $($r.Name) : exit $($r.Process.ExitCode) " + (($r.Out.Result -split "`n" | Where-Object { $_ -match 'error|LNK' } | Select-Object -First 1) -replace '\s+$', '')) } }
}
$runnable = @()
foreach ($o in $objs) { if (Test-Path "$($o.BaseName).exe") { $runnable += $o.BaseName } else { "LINK  $($o.BaseName)" } }
$ran = Start-Pool ($runnable | ForEach-Object { @{ Name = $_; File = "C:\run\$_.exe"; Arguments = "" } })
# abort() is exit 3 under MinGW and 0xC0000409 (fast fail) under the MSVC CRT
foreach ($r in $ran) { $c = $r.Process.ExitCode; if ((($c -band 255) -eq ($want[$r.Name] -band 255)) -or ($c -eq -1073740791 -and $want[$r.Name] -eq 3)) { "PASS  $($r.Name)" } else { "FAIL  $($r.Name) exit $c want $($want[$r.Name])" } }
"TIME run $($clock.Elapsed.TotalSeconds)"
