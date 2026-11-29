// [expr.const]/13: the address of a thread_local is no constant expression
thread_local int t;
void h() { static constexpr int *s = &t; }
