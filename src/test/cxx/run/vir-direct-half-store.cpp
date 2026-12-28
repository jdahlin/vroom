//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
//% flags -fvir-cxx=only
/* A two-byte helper result stored where it goes: the bytes after a _Float16
   member are another member's (x86-64's
   helpers: bench/vcc-vir-x86.py runs this there). */
extern "C" int printf(const char *, ...);

struct Half {
    _Float16 f;
    unsigned short after;
};


__attribute__((noinline)) void half(double d)
{
    Half h{0, 0x1234};
    h.f = d;
    ++h.f;
    h.f += 1;
    printf("%g %x\n", static_cast<double>(h.f), h.after);
    h.after = 0x4321;
    h.f = static_cast<_Float16>(d * 2);
    printf("%g %x\n", static_cast<double>(h.f), h.after);
}


int main(int argc, char **)
{
    half(1.5 * argc);
}
