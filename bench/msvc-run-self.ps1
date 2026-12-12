# Run the vpp-self.exe that bench/msvc-link-self.ps1 linked (vcc compiled by vcc for x86_64-pc-windows-msvc).
Set-Location C:\vccself
$exe = 'C:\vccself\vpp-self.exe'
"--- version"
& $exe --version 2>&1 | Select-Object -First 5
"exit $LASTEXITCODE"
Set-Content -Path C:\vccself\t.c -Value 'int main(void){return 7;}'
"--- E"
& $exe -E C:\vccself\t.c 2>&1 | Select-Object -First 8
"exit $LASTEXITCODE"
