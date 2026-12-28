/* A static variable that nothing in the unit writes is its initial value, and so is a const one; a
 * variable that is written, volatile, declared only or whose address escapes is loaded.
 *
 * Why: a loop over arrays that are reached through such pointers (all of TSVC) cannot be vectorized
 * while they are loaded: each could point to anything, so no two accesses can be told apart.
 *
 * TARGET: x86_64-linux-gnu
 * TEXT: get_static: \$7
 * NO-OPERAND: get_static: rip
 * TEXT: get_const: \$8
 * NO-OPERAND: get_const: rip
 * NO-OPERAND: get_pointer: pointer
 * TEXT: get_written: written\(%rip\)
 * TEXT: get_escaped: escaped\(%rip\)
 * TEXT: get_volatile: changing\(%rip\)
 * TEXT: get_extern: elsewhere
 */
static int seven = 7, written = 1, escaped = 1;
static volatile int changing = 1;
const int eight = 8;
extern const int elsewhere;
int array[4];
int *const pointer = array;
int *leak = &escaped;

int get_static(void) { return seven; }
int get_const(void) { return eight; }
int *get_pointer(void) { return pointer; }
int get_written(void) { return written; }
void write(void) { written++; }
int get_escaped(void) { return escaped; }
int get_volatile(void) { return changing; }
int get_extern(void) { return elsewhere; }
