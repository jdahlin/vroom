# Shared by the src/scripts/msvc-*.ps1 scripts (dot-sourced), on the local Windows VM and on a GitHub runner.
# MSVC_VCVARS overrides where vcvars64.bat is; else the VM's Build Tools, else vswhere's newest installation.
# -Arm64: the native tools and libraries of an arm64 Windows.
function Get-Vcvars([switch]$Arm64) {
    if ($env:MSVC_VCVARS) { return $env:MSVC_VCVARS }
    if ($Arm64) {
        $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
        $dir = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.ARM64 -property installationPath
        return "$dir\VC\Auxiliary\Build\vcvarsarm64.bat"
    }
    $vm = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
    if (Test-Path $vm) { return $vm }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $dir = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    return "$dir\VC\Auxiliary\Build\vcvars64.bat"
}
# The environment vcvars64 sets (INCLUDE, LIB, PATH, ...), imported into this process.
function Import-Vcvars([switch]$Arm64) {
    $vcvars = Get-Vcvars -Arm64:$Arm64
    cmd /c "`"$vcvars`" > nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "Env:$($Matches[1])" -Value $Matches[2] } }
}
# bsdtar: Git's GNU tar (first in a runner's PATH) reads C:\x as host C
$Tar = "$env:SystemRoot\System32\tar.exe"
