_Thread_local int tl_a = 11;
_Thread_local int tl_b;
static _Thread_local long long tl_c = 5;
int shared_counter;
int plain = 3;
__attribute__((export_name("tls_run"))) int tls_run(int x) { tl_b += x; tl_c += tl_a; __atomic_fetch_add(&shared_counter, 1, __ATOMIC_SEQ_CST); return tl_a + tl_b + (int)tl_c + plain; }
__attribute__((export_name("tls_addr"))) int *tls_addr(void) { return &tl_b; }
void _start(void) {}
