/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_float16] what _Float16 and __bf16 refuse, as clang */
typedef _Float16 H;
typedef __bf16 B;
void assignments(H h, B b)
{
    h = b;
    b = h;
    H x = b;
    B y(h);
    (H)b;
    static_cast<B>(h);
}
void narrowing(float f, int i, H h, B b)
{
    H a{100000};
    H c{65536.0};
    H d{f};
    B e{f};
    H g{i};
    int j{h};
    H k{1.0};
}
void operators(H h, B b, int i, bool t)
{
    ~h;
    h % h;
    h << 1;
    h & i;
    switch (b) {
    }
    b += h;
    h += b;
    h + b;
    t ? h : b;
}
void o(float);
void o(double);
void overloads(H h, B b)
{
    o(h);
    o(b);
}
