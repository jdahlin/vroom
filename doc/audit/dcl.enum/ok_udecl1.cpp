enum class fruit { orange, apple };
void f() { using enum fruit; fruit x = orange; (void)apple; }
