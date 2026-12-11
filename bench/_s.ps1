$s="C:\vroom\build\msvc-sysroot"
foreach ($t in $args) {
  cmd /c "build\msvc-cmake\vpp.exe -S -O2 --target=x86_64-linux-gnu -nostdinc -isystem src\headers -isystem $s\res -isystem $s\usr\include\x86_64-linux-gnu -isystem $s\usr\include src\test\vcc\$t.c -o build\$t.w.s 2> build\$t.w.err"
  "@@@ $t"
  if (Test-Path build\$t.w.s) { Get-Content build\$t.w.s } else { "NOFILE"; Get-Content build\$t.w.err | Select -First 5 }
}
