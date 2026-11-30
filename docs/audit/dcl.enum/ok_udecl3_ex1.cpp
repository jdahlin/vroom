enum class fruit { orange, apple };
struct S { using enum fruit; };
void f() { S s; (void)s.orange; (void)S::orange; fruit x = S::apple; }
