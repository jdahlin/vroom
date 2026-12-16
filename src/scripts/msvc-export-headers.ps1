# Prints vcvars64's INCLUDE directories, one per line (src/scripts/msvc-export-headers.sh copies them to build/msvc-win/N).
# With -Out DIR the five v++ compiles with (MSVC, its VS include, UCRT, um, shared; src/scripts/msvc_common.py) are copied to DIR\N here (a runner has no ssh to copy from).
param([string]$Out = '')
. "$PSScriptRoot\msvc-common.ps1"
Import-Vcvars
$dirs = @($env:INCLUDE -split ';' | Where-Object { $_ })
if (-not $dirs) { [Console]::Error.WriteLine('vcvars64 left INCLUDE empty'); exit 1 }
if (-not $Out) { $dirs; return }
New-Item -ItemType Directory -Force $Out | Out-Null
$n = 0
# (by name: an Enterprise install also lists ATLMFC, the WinRT directories and the .NET SDK)
foreach ($d in ($dirs | Where-Object { $_ -notmatch 'ATLMFC|winrt|NETFXSDK' })) {
    if (-not (Test-Path $d)) { [Console]::Error.WriteLine("not found: $d"); exit 1 }
    robocopy $d "$Out\$n" /E /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { [Console]::Error.WriteLine("robocopy of $d failed ($LASTEXITCODE)"); exit 1 }
    $n++
}
exit 0
