#!/bin/bash
# bench/msvc-asm.sh DIR FILE [flags]: diff vpp's -S of src/test/DIR/FILE, MSVC build against the Linux build (doc/PLAN-msvc-host.md H6)
d=$1; f=$2; shift 2
root=$(cd "$(dirname "$0")/.." && pwd); S=$root/build/msvc-sysroot
fl="-S -O2 --target=x86_64-linux-gnu -nostdinc -isystem $root/src/headers -isystem $S/res -isystem $S/usr/include/x86_64-linux-gnu -isystem $S/usr/include"
dump=""; lo="-o /tmp/claude-1000/l.s"; [ -n "$DUMP" ] && dump="-fvir-dump-after=$DUMP"
x=""; case $f in *.cpp) x="-x c++ -std=c++20 -fno-exceptions -fno-rtti -w -I $root/src/test/rt/include";; esac
(cd $root/src/test/$d && $root/build/linux/src/vpp $fl $x $dump "$@" $f -o /tmp/claude-1000/l.s 2>/tmp/claude-1000/l.err)
[ -n "$DUMP" ] && cp /tmp/claude-1000/l.err /tmp/claude-1000/l.s
cat > $root/bench/_asm.ps1 <<EOT
\$s="C:\vroom\build\msvc-sysroot"
Set-Location C:\vroom\src\test\\${d//\//\\}
cmd /c "C:\vroom\build\msvc-cmake\vpp.exe -S -O2 --target=x86_64-linux-gnu -nostdinc -isystem C:\vroom\src\headers -isystem \$s\res -isystem \$s\usr\include\x86_64-linux-gnu -isystem \$s\usr\include ${x//$root/C:\\vroom} $dump $* $f -o C:\vroom\build\w.s 2>&1" | % { "ASM|" + \$_ }
if (-not "$DUMP") { Get-Content C:\vroom\build\w.s | % { "ASM|" + \$_ } }
EOT
"$root/bench/msvc-cmake.sh" '& .\bench\_asm.ps1' 2>&1 | grep -a '^ASM|' | sed 's/^ASM|//; s/\r$//' > /tmp/claude-1000/w.s
rm -f $root/bench/_asm.ps1
diff /tmp/claude-1000/l.s /tmp/claude-1000/w.s | head -${LINES_MAX:-30}
