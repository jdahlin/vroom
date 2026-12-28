//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
// The direct VIR builder: a class that is one half is 2 bytes, though it is
// passed and returned in a 4-byte register piece ([expr.call]): neither the
// result's store nor an argument's load goes past the object.
//% flags -fvir-cxx=only
inline void *operator new(__SIZE_TYPE__, void *p) noexcept
{
    return p;
}

struct H {
    _Float16 h;
};

__attribute__((noinline)) H make_h()
{
    return {1.5f};
}

__attribute__((noinline)) int take(H h)
{
    return static_cast<int>(h.h * 2);
}

int main()
{
    alignas(4) unsigned short words[2] = {0, 5};
    H *made = new (words) H(make_h());
    if (words[1] != 5)
        return 1;
    if (take(*made) != 3)
        return 2;
    return 0;
}
