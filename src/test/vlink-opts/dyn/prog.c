/* the program: every definition but `only_here` has another in a shared object */
int f_used(void);
int only_here(void) { return 3; }
int f_default(void) { return 2; }
__attribute__((visibility("hidden"))) int f_hidden(void) { return 2; }
__attribute__((visibility("protected"))) int f_protected(void) { return 2; }
int f_local(void) { return 2; }
int f_listed(void) { return 2; }
int f_weak_here(void) { return 2; }
__attribute__((weak)) int f_weak_in_program(void) { return 2; }
int data = 2, bss;
__attribute__((common)) int common;
__attribute__((common)) int common_larger_here[1];
int v_default(void) { return 2; }
int v_old(void) { return 2; }
int v_referenced(void) { return 2; }
void _start(void) { f_used(); }
