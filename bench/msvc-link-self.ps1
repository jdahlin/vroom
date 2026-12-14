# Link the objects of vcc's own sources (compiled by v++ for x86_64-pc-windows-msvc on Linux, in the archive
# C:\vccself-objs.tgz) into v++.exe with MSVC's link.exe, then run it.
# With -Vlink PATH (a vlink for this host), vlink links the same objects and libraries with the same
# command line as a second step into vxx-self-vlink.exe; link.exe's image stays the reference.
param([string]$Out = 'vxx-self.exe', [string]$Work = 'C:\vccself', [string]$Archive = 'C:\vccself-objs.tgz', [string]$Vlink = '')
. "$PSScriptRoot\msvc-common.ps1"
Remove-Item $Work -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $Work | Out-Null
& $Tar -xzf $Archive -C $Work
$count = (Get-ChildItem $Work\msvc -Filter *.obj).Count
"objects: $count"
Import-Vcvars
Set-Location $Work
Get-ChildItem $Work\msvc -Filter *.obj | ForEach-Object { $_.FullName } | Set-Content objs.rsp
$libs = "msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib user32.lib advapi32.lib ws2_32.lib oldnames.lib shell32.lib ole32.lib dbghelp.lib $Work\msvc\libvccrt.a" -split ' '
$link = (Get-Command link.exe).Source
& $link /nologo /OUT:$Out /SUBSYSTEM:CONSOLE /STACK:67108864 /OPT:REF /MAP:vxx-self.map /FORCE:UNRESOLVED '@objs.rsp' @libs > link.log 2>&1
Get-Content link.log -TotalCount 60
if (Test-Path $Out) { "linked: $((Get-Item $Out).Length) bytes" } else { "LINK FAILED"; exit 1 }
if ($Vlink) {
    # (Import-Vcvars left the SDK's LIB in the environment)
    $libdirs = ($env:LIB -split ';' | Where-Object { $_ }) | ForEach-Object { "/LIBPATH:$_" }
    $sw = [Diagnostics.Stopwatch]::StartNew()
    & $Vlink /nologo /OUT:vxx-self-vlink.exe /SUBSYSTEM:CONSOLE /STACK:67108864 /OPT:REF /MAP:vxx-self-vlink.map /FORCE:UNRESOLVED $libdirs "@objs.rsp" @libs 2>&1 | Select-Object -First 30
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path vxx-self-vlink.exe)) { "vlink failed (exit $LASTEXITCODE)"; exit 1 }
    "vlink: $($sw.Elapsed.TotalSeconds) s, $((Get-Item vxx-self-vlink.exe).Length) bytes"
    & .\vxx-self-vlink.exe --version 2>&1 | Select-Object -First 2
    # (v++ prints its usage and exits 2 without input: what the link.exe image does too)
    if ($LASTEXITCODE -ne 2) { "vxx-self-vlink.exe --version: exit $LASTEXITCODE, want 2"; exit 1 }
}
