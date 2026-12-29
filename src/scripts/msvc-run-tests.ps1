# -Work/-Archive/-Self/-Root: where the programs are built, the archive, the linked vxx-self.exe and its libvccrt.a
# directory, the tree holding the sources and build/msvc-* headers (the VM's defaults: C:\run, Z:\).
# -Arm64: on an arm64 Windows, the objects are the archive's (vtest --msvc-run emit-arm64), and -Runtime is vccrt-arm64.lib.
# -Level: the optimization level -Compile compiles at.
param([switch]$Compile, [switch]$Arm64, [string]$Runtime = '', [string]$Work = 'C:\run', [string]$Archive = 'C:\runtests.tgz',
      [string]$Self = 'C:\vccself', [string]$Root = 'Z:\', [int]$Width = 16, [int]$Level = 1)
. "$PSScriptRoot\msvc-common.ps1"
# an argument of ProcessStartInfo.Arguments with spaces in it needs quotes
function Q($p) { return '"' + $p + '"' }
# the first line of a tool's output that names an error, else its first line
function First-Error($text) {
    $lines = @($text -split "`n")
    $line = $lines | Where-Object { $_ -match 'error|LNK' } | Select-Object -First 1
    if (-not $line) { $line = $lines[0] }
    return "$line".Trim()
}
# Link and run every object of C:\runtests.tgz (compiled by v++ for x86_64-pc-windows-msvc) as a program with libvccrt.a,
# and compare its exit code with expected.txt (the archive's: the tests' own .expect files): "PASS name", "FAIL name exit N want M", or "LINK name",
# "COMPILE name", "CRASH name" and "EMPTY name" with the reason behind the name.
# vcvars runs once (its environment is imported); the links run 8 at a time, the programs 8 at a time.
Remove-Item $Work -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $Work | Out-Null
& $Tar -xzf $Archive -C $Work
Set-Location $Work
Import-Vcvars -Arm64:$Arm64
if (-not $Runtime) { $Runtime = "$Self\msvc\libvccrt.a" }
$Root = $Root.TrimEnd('\', '/')
$libs = "msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib oldnames.lib legacy_stdio_definitions.lib $(Q $Runtime)"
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
foreach ($l in Get-Content $Work\expected.txt) { $f = $l -split ' '; $want[$f[0]] = [int]$f[1] }
if ($Compile) {
    # compile on Windows: vxx-self.exe (vcc built for this target, linked by link.exe) on the sources of the share
    $inc = @("$Root/build/msvc-libcxx/v1", "$Root/build/msvc-clang-include") + (Get-ChildItem "$Root/build/msvc-win" -Directory | Sort-Object { [int]$_.Name } | ForEach-Object { "$Root/build/msvc-win/$($_.Name)" })
    $flags = '--target=x86_64-pc-windows-msvc -std=c++20 -w ' + "-O$Level" + ' -x c++ -c ' + (($inc | ForEach-Object { "-isystem $(Q $_)" }) -join ' ')
    # a line of sources.txt, split: the name, the source, its flags if it has any (2..1 would count down, and give the source again)
    function Compile-Job($f) {
        $own = ($f | Select-Object -Skip 2) -join ' '
        @{ Name = $f[0]; Dir = $Root; File = "$Self\vxx-self.exe"; Arguments = "$flags $own $(Q "$Root/$($f[1])") -o $(Q "$Work\$($f[0]).obj")" }
    }
    $compiled = Start-Pool (Get-Content $Work\sources.txt | ForEach-Object { Compile-Job ($_ -split ' ') })
    # a compile that failed is run once more, alone: a header read as cut short on the share (an
    # "unterminated conditional directive" in a file that is whole) passes, a real refusal fails again
    $again = @($compiled | Where-Object { -not (Test-Path "$Work\$($_.Name).obj") -or (Get-Item "$Work\$($_.Name).obj").Length -le 252 } | ForEach-Object { $c = $_; (Get-Content $Work\sources.txt | ForEach-Object { $f = $_ -split ' '; if ($f[0] -eq $c.Name) { Compile-Job $f } }) })
    foreach ($j in $again) { [Console]::Error.WriteLine("retry compile $($j.Name)") }
    if ($again.Count) { $second = Start-Pool $again; $compiled = @($compiled | Where-Object { $again.Name -notcontains $_.Name }) + $second }
    # (a source read cut short on the share gives a valid, empty object: 252 bytes, no main; still empty
    # after the retry, it did not compile)
    $emptied = @{}
    foreach ($j in $again) { $f = "$Work\$($j.Name).obj"; if ((Test-Path $f) -and (Get-Item $f).Length -le 252) { Remove-Item $f; $emptied[$j.Name] = $true } }
    "TIME compile $($clock.Elapsed.TotalSeconds)"; $clock.Restart()
    # a source that produced no object did not compile: say so (it is not a pass)
    $why = @{}
    foreach ($c in $compiled) { $why[$c.Name] = "exit $($c.Process.ExitCode) " + (First-Error $c.Err.Result) }
    foreach ($l in Get-Content $Work\sources.txt) { $nm = ($l -split ' ')[0]; if (-not (Test-Path "$Work\$nm.obj")) {
        # only the compiler's own refusal (exit 1) is COMPILE: an emptied
        # read of the source or a crash is reported as such
        $token = 'COMPILE'
        if ($emptied[$nm]) { $token = 'EMPTY' } elseif ($compiled | Where-Object { $_.Name -eq $nm -and $_.Process.ExitCode -ne 1 }) { $token = 'CRASH' }
        "$token  $nm $($why[$nm])"
        if ($token -eq 'CRASH') { foreach ($c in ($compiled | Where-Object { $_.Name -eq $nm })) { foreach ($e in (($c.Err.Result -split "`n") | Select-Object -First 12)) { [Console]::Error.WriteLine("  $nm | $($e.TrimEnd())") } } } } }
}
# what the cross-compiler refused
if ($Arm64) { Get-Content $Work\compile.txt }
$objs = Get-ChildItem $Work -Filter *.obj
$linked = Start-Pool ($objs | ForEach-Object { @{ Name = $_.BaseName; File = (Get-Command link.exe).Source; Arguments = "/nologo /OUT:$($_.BaseName).exe /SUBSYSTEM:CONSOLE $(Q $_.FullName) $libs" } })
"TIME link $($clock.Elapsed.TotalSeconds)"; $clock.Restart()
# a link that failed is run once more (the pool's parallel links sometimes lose one)
$relink = @($objs | Where-Object { -not (Test-Path "$($_.BaseName).exe") } | ForEach-Object { @{ Name = $_.BaseName; File = (Get-Command link.exe).Source; Arguments = "/nologo /OUT:$($_.BaseName).exe /SUBSYSTEM:CONSOLE $(Q $_.FullName) $libs" } })
foreach ($j in $relink) { [Console]::Error.WriteLine("retry link $($j.Name)") }
$unlinked = @{}
if ($relink.Count) {
    foreach ($r in (Start-Pool $relink)) { if (-not (Test-Path "$($r.Name).exe")) { $unlinked[$r.Name] = "exit $($r.Process.ExitCode) " + (First-Error $r.Out.Result) } }
}
$runnable = @()
foreach ($o in $objs) { if (Test-Path "$($o.BaseName).exe") { $runnable += $o.BaseName } else { "LINK  $($o.BaseName) $($unlinked[$o.BaseName])" } }
$ran = Start-Pool ($runnable | ForEach-Object { @{ Name = $_; File = "$Work\$_.exe"; Arguments = "" } })
foreach ($r in $ran) {
    $c = $r.Process.ExitCode
    $w = $want[$r.Name]
    if ($null -eq $w) { "FAIL  $($r.Name) exit $c want (none)"; continue }
    # an .expect file has POSIX's exit status, the low byte; an NTSTATUS error (0xC0000000 and up) is a crash
    $same = ($c -band 255) -eq $w -and -not ($c -ge -1073741824 -and $c -lt -805306368)
    if ($same) { "PASS  $($r.Name)" } else { "FAIL  $($r.Name) exit $c want $w" }
}
"TIME run $($clock.Elapsed.TotalSeconds)"
exit 0
