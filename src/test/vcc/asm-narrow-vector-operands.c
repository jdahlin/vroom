/* chars, shorts and half-precision numbers in the
   vector registers of an asm statement, as inputs, outputs and both */
int printf(const char *, ...);

#define CHECK(x)                                                               \
    do {                                                                       \
        if (!(x)) {                                                            \
            printf("line %d\n", __LINE__);                                     \
            return 1;                                                          \
        }                                                                      \
    } while (0)

#if !defined(__wasm__) /* (no _Float16) */
static _Float16 half_of(unsigned short x)
{
    _Float16 to;
    __builtin_memcpy(&to, &x, sizeof to);
    return to;
}
#endif
static unsigned short bits_of(const void *from)
{
    unsigned short to;
    __builtin_memcpy(&to, from, sizeof to);
    return to;
}

int main()
{
#if defined(__aarch64__)
    _Float16 pair[2] = {half_of(0x3e00), half_of(0x7bff)};
    signed char c = -100, d = -100;
    __asm__("sqadd %b0, %b1, %b2" : "=w"(c) : "w"(c), "w"(d));
    CHECK(c == -128);
    signed char bytes[3] = {1, 2, 3};
    __asm__("sqadd %b0, %b0, %b1" : "+w"(bytes[1]) : "w"(bytes[2]));
    CHECK(bytes[0] == 1 && bytes[1] == 5 && bytes[2] == 3);

    unsigned short s = 65535, t = 9;
    __asm__("uqadd %h0, %h1, %h2" : "=w"(s) : "w"(s), "w"(t));
    CHECK(s == 65535);
    short of[3] = {7, -30000, 8};
    __asm__("sqadd %h0, %h0, %h1" : "+w"(of[1]) : "w"((short)-20000));
    CHECK(of[0] == 7 && of[1] == -32768 && of[2] == 8);

    /* a move of the low half: the upper bits of the register are not read */
    _Float16 h;
    __asm__("mov %0.8b, %1.8b" : "=w"(h) : "w"(pair[1]));
    CHECK(bits_of(&h) == 0x7bff);
    __asm__("fneg %0.2s, %0.2s\n\teor %0.8b, %0.8b, %0.8b" : "+w"(pair[0]));
    CHECK(bits_of(&pair[0]) == 0);
    CHECK(bits_of(&pair[1]) == 0x7bff);
    float wide;
    __asm__("fcvt %s0, %h1" : "=w"(wide) : "w"(half_of(0x3e00)));
    CHECK(wide == 1.5f);

    __bf16 b, e;
    __builtin_memcpy(&b, (unsigned short[]){0x3fc0}, sizeof b);
    __asm__("mov %0.8b, %1.8b" : "=w"(e) : "0"(b), "w"(b));
    CHECK(bits_of(&e) == 0x3fc0);
#endif
    return 0;
}
