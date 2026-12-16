#!/bin/sh
# Build v++.exe with MSVC through CMake in the Windows VM and run a PowerShell command there (src/scripts/msvc-cmake.ps1).
cd ~/vm/winmsvc || exit 1
./vm.sh ssh -o LogLevel=ERROR "& Z:\\src\\scripts\\msvc-cmake.ps1 '$*'"
