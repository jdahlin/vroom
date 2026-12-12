# Link the objects of vcc's own sources (compiled by vpp for x86_64-pc-windows-msvc on Linux, copied to
# C:\vccself-objs.tgz) into vpp.exe with MSVC's link.exe, then run it.
param([string]$Out = 'vpp-self.exe')
Remove-Item C:\vccself -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory C:\vccself | Out-Null
tar -xzf C:\vccself-objs.tgz -C C:\vccself
$count = (Get-ChildItem C:\vccself\msvc -Filter *.obj).Count
"objects: $count"
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
Set-Location C:\vccself
Get-ChildItem C:\vccself\msvc -Filter *.obj | ForEach-Object { $_.FullName } | Set-Content objs.rsp
$libs = 'msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib user32.lib advapi32.lib ws2_32.lib oldnames.lib shell32.lib ole32.lib dbghelp.lib C:\vccself\msvc\libvccrt.a'
cmd /c "`"$vcvars`" > nul && link /nologo /OUT:$Out /SUBSYSTEM:CONSOLE /STACK:67108864 /OPT:REF /MAP:vpp-self.map /FORCE:UNRESOLVED @objs.rsp $libs > link.log 2>&1"
Get-Content link.log -TotalCount 60
if (Test-Path $Out) { "linked: $((Get-Item $Out).Length) bytes" }
