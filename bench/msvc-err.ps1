# Run vpp-self.exe on C:\vccself\f.c and show the first lines of its stderr.
Set-Location C:\vccself
Set-Content -Path C:\vccself\f.c -Value "int f(int x){return x+1;}`nint g(int x){return f(x)*2;}"
$p = Start-Process -FilePath C:\vccself\vpp-self.exe -ArgumentList @('-c','-O0','-j1','C:\vccself\f.c','-o','C:\vccself\f.obj') -PassThru -NoNewWindow -RedirectStandardError C:\vccself\err.txt -Wait
Get-Content C:\vccself\err.txt -TotalCount 25
