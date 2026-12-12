#!/bin/sh
# Build vpp.exe with MSVC through CMake in the Windows VM and run a PowerShell command there (bench/msvc-cmake.ps1).
cd ~/vm/winmsvc || exit 1
./vm.sh ssh -o LogLevel=ERROR "& Z:\\bench\\msvc-cmake.ps1 '$*'"
