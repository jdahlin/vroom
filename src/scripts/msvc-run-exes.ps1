# Run each executable of C:\vccexes.tgz (src/scripts/msvc-self.py --vlink: linked on Linux by vlink): PASS when the exit code is 0.
Remove-Item C:\vccexes -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory C:\vccexes | Out-Null
tar -xzf C:\vccexes.tgz -C C:\vccexes
if ($LASTEXITCODE -ne 0) { "tar failed (exit $LASTEXITCODE)"; exit 1 }
Set-Location C:\vccexes
$failed = 0; $ran = 0
foreach ($t in Get-ChildItem C:\vccexes -Filter *.exe) {
    $out = & $t.FullName 2>&1
    $ran++
    if ($LASTEXITCODE -eq 0) { "PASS  $($t.BaseName)" } else { $failed++; "FAIL  $($t.BaseName) (exit $LASTEXITCODE)"; $out | Select-Object -First 6 }
}
if ($ran -eq 0 -or $failed -gt 0) { "ran $ran, failed $failed"; exit 1 }
