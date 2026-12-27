// A bit-field is read and written in the bytes its bits are in (sema2's lowering, bit_field_place).
// Why: the bytes after them are another memory location ([intro.memory]/3), which another thread
// may write; and a run of bit-fields that is an integer's size is one access, not two.
// ROW: none
// LEVEL: -O1
// TARGETS: x64
// CHECK: apart: = store\.1|store\.1
// COUNT: apart: (load|store)\.4: 0
// COUNT: whole_run: store\.4: 1
// COUNT: whole_run: store\.(1|2): 0
struct Apart { int field : 8; char neighbour; };
extern "C" void apart(Apart *p) { p->field = 1; }
struct Run { long first : 17; int second : 15; };
extern "C" void whole_run(Run *p) { p->first = 1; }
