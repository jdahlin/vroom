// [basic.stc.auto]/1: a block's locals and temporaries end with it, so
// sibling blocks share their stack storage: eight 4 KiB buffers whose
// addresses escape make a frame of one or two, not of eight
struct Big {
    char bytes[4096];
};
[[gnu::noinline]] void use(char *p) { asm volatile("" : : "r"(p) : "memory"); }
[[gnu::noinline]] Big make() { return {}; }

[[gnu::noinline]] long frame_size(int depth, int which, char *outer)
{
    char probe = 0;
    use(&probe);
    if (depth)
        return frame_size(depth - 1, which, &probe);
    switch (which) {
    case 0: { Big a; use(a.bytes); break; }
    case 1: { Big b; use(b.bytes); break; }
    case 2: { Big c; use(c.bytes); break; }
    case 3: { Big d; use(d.bytes); break; }
    case 4: { use(make().bytes); break; }
    case 5: { use(make().bytes); break; }
    case 6: { const Big &r = make(); use(const_cast<char *>(r.bytes)); break; }
    case 7: { const Big &s = make(); use(const_cast<char *>(s.bytes)); break; }
    }
    return outer - &probe;
}

int main()
{
    long size = frame_size(1, 8, nullptr);
#ifdef __OPTIMIZE__
    return size < 0 || size > 3 * 4096;
#else
    return size < 0; // (-O0 keeps each named local apart, as clang)
#endif
}
