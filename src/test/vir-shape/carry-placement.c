// carry-placement: the carry of the low halves' addition is tested right
// behind it, so the lowerings read the addition's flags (adds/adc, add/adc).
// ROW: carry-placement
// CHECK: addc: (v\d+):i64 = add v0, v2
// CHECK-NEXT: addc: icmp.ult v\d+, v0
unsigned __int128 addc(unsigned __int128 a, unsigned __int128 b) { return a + b; }
