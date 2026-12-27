/* libver.so: v_default@@V2 and v_referenced@@V2, and v_old@V1, which is no default version */
int v_default(void) { return 1; }
int v_referenced(void) { return 1; }
int old(void) { return 1; }
__asm__(".symver old, v_old@V1");
