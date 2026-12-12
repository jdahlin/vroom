# Run from an x64 MSVC developer shell, on a checkout visible in Windows.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ('vcc process test-' + [guid]::NewGuid())
[void](New-Item -ItemType Directory -Path $tmp)
try {
    Push-Location $tmp
    try {
        & cl.exe /nologo /std:c++20 /EHsc /W4 /WX "/I$root\src\include" `
            "/I$root\src\include\host-windows" `
            (Join-Path $root 'src\test\port\process-test.cpp') "/Fe$tmp\test.exe"
        if ($LASTEXITCODE -ne 0) { exit 1 }
        & (Join-Path $tmp 'test.exe')
        if ($LASTEXITCODE -ne 0) { exit 1 }
    } finally { Pop-Location }
} finally { Remove-Item -LiteralPath $tmp -Recurse -Force }
