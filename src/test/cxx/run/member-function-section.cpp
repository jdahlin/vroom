//% skip when=os:emscripten why=wasm-ld defines no __start_ symbol of a section of code
//% skip when=os:darwin why=ELF section names (Mach-O's are SEGMENT,SECTION)
// [ext:gnu_attributes] section on a member function declared in its class
// (abseil's LowLevelAlloc::Alloc): the definition, in the class or out of
// it, goes into that section.
extern "C" char __start_member_sec[], __stop_member_sec[];

struct arena {
    static int alloc(int n) __attribute__((section("member_sec")));
    __attribute__((section("member_sec"))) int release(int n)
    {
        return n - 1;
    }
    static int elsewhere(int n);
};

int arena::alloc(int n)
{
    return n + 1;
}

int arena::elsewhere(int n)
{
    return n;
}

template <class T> struct box {
    __attribute__((section("member_sec"))) static int size()
    {
        return sizeof(T);
    }
};

bool inside(void *p)
{
    return reinterpret_cast<char *>(p) >= __start_member_sec &&
           reinterpret_cast<char *>(p) < __stop_member_sec;
}

int main()
{
    arena a;
    if (arena::alloc(1) + a.release(5) + box<int>::size() != 10)
        return 1;
    if (!inside(reinterpret_cast<void *>(&arena::alloc)))
        return 2;
    if (!inside(reinterpret_cast<void *>(&box<int>::size)))
        return 3;
    if (inside(reinterpret_cast<void *>(&arena::elsewhere)))
        return 4;
    return 0;
}
