// induction-offsets: an `int` counter that a signed compare against a constant bounds gets a byte
// offset of its own as an unsigned one does (the sign extension of the start, the offset stepping
// 4 a round): no sign extension and no multiply by 4 in the loop, the compare on the offset (the
// preheader makes the start's offset once).
// ROW: induction-offsets
// STAGE: induction-offsets
// CHECK: walk: ext.4s v\d+
// CHECK-NEXT: walk: mul v\d+, 4
// CHECK: walk: icmp.sge v\d+, 4000
// CHECK: walk: ptradd @b, v\d+
// CHECK-NEXT: walk: load.4[su] v\d+
// CHECK-NEXT: walk: call
// CHECK-NEXT: walk: add v\d+, 4
extern int b[1000];
void sink(int);
void walk(int s)
{
    for (int i = s; i < 1000; i++)
        sink(b[i]);
}
