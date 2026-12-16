# Run in an x64 MSVC developer shell, with this checkout visible on Windows.
# Usage: powershell -File src/scripts/cxx-mangle-msvc.ps1 [-Tests path]
# Expected names are checked against defined externals in cl's COFF objects.
param([string]$Tests = (Join-Path $PSScriptRoot '..\..\src\test\cxx\mangle-ms'))
$ErrorActionPreference = 'Stop'
$testsPath = (Resolve-Path -LiteralPath $Tests).Path
$files = @(Get-ChildItem -LiteralPath $testsPath -Filter '*.cpp' -File | Sort-Object Name)
if ($files.Count -eq 0) { throw "No mangling fixtures in $testsPath" }
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ('vcc-msvc-mangle-' + [guid]::NewGuid())
[void](New-Item -ItemType Directory -Path $tmp)
$failed = 0
try {
    foreach ($file in $files) {
        $expected = @()
        $refusals = $false
        foreach ($line in [System.IO.File]::ReadAllLines($file.FullName)) {
            if ($line -match '^// MSVC: (\S+)$') { $expected += $Matches[1] }
            if ($line -match '^// MSVC-UNSUPPORTED: (\d+)$') { $refusals = $true }
        }
        if ($expected.Count -eq 0 -and -not $refusals) {
            Write-Host "FAIL $($file.Name): no expectations"
            $failed++
            continue
        }
        $obj = Join-Path $tmp ($file.BaseName + '.obj')
        $compile = & cl.exe /nologo /std:c++20 /EHsc /c "/Fo$obj" $file.FullName 2>&1
        if ($LASTEXITCODE -ne 0) {
            Write-Host "FAIL $($file.Name): cl failed`n$compile"
            $failed++
            continue
        }
        $dump = & dumpbin.exe /nologo /symbols $obj 2>&1
        if ($LASTEXITCODE -ne 0) {
            Write-Host "FAIL $($file.Name): dumpbin failed`n$dump"
            $failed++
            continue
        }
        $defined = [System.Collections.Generic.HashSet[string]]::new(
            [System.StringComparer]::Ordinal)
        foreach ($line in $dump) {
            if ($line -match '\bSECT\S*\s+.*\bExternal\s+\|\s+(\S+)') {
                [void]$defined.Add($Matches[1])
            }
        }
        $missing = @($expected | Where-Object { -not $defined.Contains($_) })
        if ($missing.Count) {
            Write-Host "FAIL $($file.Name): missing $($missing -join ', ')"
            $failed++
        } else {
            Write-Host "ok $($file.Name): $($expected.Count) symbols"
        }
    }
} finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force
}
if ($failed) { exit 1 }
