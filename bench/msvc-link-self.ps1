# Link the objects of vcc's own sources (compiled by vpp for x86_64-pc-windows-msvc on Linux, copied to
# C:\vccself-objs.tgz) into vpp.exe with MSVC's link.exe, then run it.
# With -Vlink PATH (a vlink for this host), vlink links the same objects and libraries with the same
# command line as a second step into vpp-self-vlink.exe; link.exe's image stays the reference.
param([string]$Out = 'vpp-self.exe', [string]$Vlink = '')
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
if ($Vlink -and (Test-Path $Out)) {
    $env:LIB = (cmd /c "`"$vcvars`" > nul && set LIB" | Where-Object { $_ -like 'LIB=*' }) -replace '^LIB=', ''
    $libdirs = ($env:LIB -split ';' | Where-Object { $_ }) | ForEach-Object { "/LIBPATH:$_" }
    $sw = [Diagnostics.Stopwatch]::StartNew()
    & $Vlink /nologo /OUT:vpp-self-vlink.exe /SUBSYSTEM:CONSOLE /STACK:67108864 /OPT:REF /MAP:vpp-self-vlink.map /FORCE:UNRESOLVED $libdirs "@objs.rsp" ($libs -split ' ') 2>&1 | Select-Object -First 30
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path vpp-self-vlink.exe)) { "vlink failed (exit $LASTEXITCODE)"; exit 1 }
    "vlink: $($sw.Elapsed.TotalSeconds) s, $((Get-Item vpp-self-vlink.exe).Length) bytes"
    & .\vpp-self-vlink.exe --version 2>&1 | Select-Object -First 2
    # (vpp prints its usage and exits 2 without input: what the link.exe image does too)
    if ($LASTEXITCODE -ne 2) { "vpp-self-vlink.exe --version: exit $LASTEXITCODE, want 2"; exit 1 }
}
