$s="C:\vroom\build\msvc-sysroot"
cmd /c "build\msvc-cmake\vpp.exe -S -O2 --target=x86_64-linux-gnu -nostdinc -isystem src\headers -isystem $s\res -isystem $s\usr\include\x86_64-linux-gnu -isystem $s\usr\include src\test\vcc\stdc_rotate.c -o build\r.w.s"
Get-Content build\r.w.s
