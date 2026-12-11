cd C:\vroom\build
foreach ($l in "X0 = %xmm4`n pxor X0, %xmm1`nmovl (%rax), %eax","X0 = %xmm4`n pxor X0, %xmm1`noutb %al, (%dx)","X0 = %xmm4`n pxor X0, %xmm1`ninb (%dx), %al","X0 = %xmm4`n pxor X0, %xmm1`nin `$5, %al") {
  Set-Content -Encoding ascii t.s "$l`n"
  "== $($l -replace "`n",' ; ')"; & C:\vroom\build\msvc-cmake\vasm.exe --target=x86_64 t.s -o t.o 2>&1 | Select -First 1
}
