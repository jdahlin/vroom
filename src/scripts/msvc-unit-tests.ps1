# Link and run each unit test (src/test/common, src/test/port) compiled by v++ for x86_64-pc-windows-msvc
# (src/scripts/msvc-self.py --tests puts the objects in C:\vccut.tgz): NAME-test.*.obj plus lib_*.obj, libvccrt.a.
# Prints PASS/FAIL/LINK per test; the exit code is the number that did not pass.
param([string]$Work = 'C:\vccut', [string]$Archive = 'C:\vccut.tgz')
. "$PSScriptRoot\msvc-common.ps1"
Remove-Item $Work -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $Work | Out-Null
& $Tar -xzf $Archive -C $Work
Import-Vcvars
Set-Location $Work
$libs = "msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib user32.lib advapi32.lib ws2_32.lib oldnames.lib shell32.lib ole32.lib dbghelp.lib $Work\libvccrt.a" -split ' '
$lib = @(Get-ChildItem $Work -Filter lib_*.obj | ForEach-Object { $_.FullName })
$link = (Get-Command link.exe).Source
$bad = 0
foreach ($t in Get-ChildItem $Work -Filter *-test.*.obj) {
    $name = $t.Name -replace '\.(c|cpp)\.obj$', ''
    & $link /nologo /OUT:$name.exe /SUBSYSTEM:CONSOLE $t.FullName @lib @libs > $name.link.log 2>&1
    if (-not (Test-Path "$name.exe")) {
        "LINK  $name"
        Get-Content "$name.link.log" -TotalCount 4
        $bad++
        continue
    }
    $out = & ".\$name.exe" 2>&1
    if ($LASTEXITCODE -eq 0) { "PASS  $name" } else { "FAIL  $name (exit $LASTEXITCODE)"; $out | Select-Object -First 6; $bad++ }
}
exit $bad
