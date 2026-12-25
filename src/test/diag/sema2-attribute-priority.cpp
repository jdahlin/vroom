/* diag-vxx-flags: -std=c++20  */
/* [ext:gnu_attributes]: a priority is an integral constant expression, init_priority's of 101 to 65535 */
struct s { s(); };
int x;
__attribute__((init_priority(-1))) s a;
__attribute__((init_priority(x))) s b;
__attribute__((init_priority(70000))) s c;
__attribute__((constructor(x))) void d();
__attribute__((constructor(4294967296))) void e();
__attribute__((init_priority(200 + 1))) s f;
