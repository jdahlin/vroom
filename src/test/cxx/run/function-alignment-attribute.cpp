//% skip when=os:emscripten why=a function's address is its index in the table
/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_attributes]: aligned(N) of a function, a member template's too */
struct Drawer {
    template <class W> __attribute__((aligned(64))) static void draw(W *w) { ++*w; }
};
__attribute__((aligned(128))) void small() {}
void declared() __attribute__((aligned(256)));
void declared() {}
template <class F> static unsigned long at(F *f) { return reinterpret_cast<unsigned long>(f); }
int main()
{
    int n = 0;
    Drawer::draw(&n);
    return n != 1 || at(&Drawer::draw<int>) % 64 || at(&small) % 128 || at(&declared) % 256;
}
