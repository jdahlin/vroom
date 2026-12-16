# Run the vxx-self.exe that src/scripts/msvc-link-self.ps1 linked (vcc compiled by vcc for x86_64-pc-windows-msvc):
# preprocess and compile a small C file; the exit code is 0 when both work.
param([string]$Work = 'C:\vccself')
Set-Location $Work
$exe = "$Work\vxx-self.exe"
Set-Content -Path $Work\t.c -Value 'int main(void){return 7;}'
"--- E"
& $exe -E $Work\t.c 2>&1 | Select-Object -First 8
$e = $LASTEXITCODE
"exit $e"
if ($e -ne 0) { exit 1 }
"--- c"
Remove-Item $Work\t.obj -ErrorAction SilentlyContinue
& $exe --target=x86_64-pc-windows-msvc -c $Work\t.c -o $Work\t.obj 2>&1 | Select-Object -First 8
if (-not (Test-Path $Work\t.obj) -or (Get-Item $Work\t.obj).Length -lt 100) { "no object"; exit 1 }
"object: $((Get-Item $Work\t.obj).Length) bytes"
exit 0
