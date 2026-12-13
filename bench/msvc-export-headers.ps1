# Prints vcvars64's INCLUDE directories, one per line (bench/msvc-export-headers.sh copies them to build/msvc-win/N).
# With -Out DIR the first five (MSVC, its VS include, UCRT, um, shared: what vpp compiles with, bench/msvc_common.py)
# are copied to DIR\N here (a runner has no ssh to copy from).
param([string]$Out = '')
. "$PSScriptRoot\msvc-common.ps1"
Import-Vcvars
$dirs = @($env:INCLUDE -split ';' | Where-Object { $_ })
if (-not $Out) { $dirs; return }
New-Item -ItemType Directory -Force $Out | Out-Null
$n = 0
foreach ($d in ($dirs | Select-Object -First 5)) {
    if (Test-Path $d) { robocopy $d "$Out\$n" /E /NFL /NDL /NJH /NJS /NP | Out-Null } else { "not found: $d" }
    $n++
}
$global:LASTEXITCODE = 0
