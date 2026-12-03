// [expr.cond]/6, [over.built]/27: operands of two different class types,
// neither convertible to the other, each with a conversion function to an
// arithmetic type: overload resolution picks the built-in candidate
// LR operator?:(bool, L, R), the operands are converted by their
// conversion functions and /7.3's usual arithmetic conversions give the
// result type (LLVM's ELF.h: e_phnum == PN_XNUM ? sh_info : e_phnum, a
// 16-bit and a 32-bit packed_endian_specific_integral).

template <class T> struct packed {
    unsigned char bytes[sizeof(T)];
    explicit packed(T v)
    {
        for (unsigned i = 0; i < sizeof(T); i++)
            bytes[i] = static_cast<unsigned char>(v >> (8 * i));
    }
    operator T() const
    {
        T v = 0;
        for (unsigned i = 0; i < sizeof(T); i++)
            v |= static_cast<T>(static_cast<T>(bytes[i]) << (8 * i));
        return v;
    }
};

struct header {
    packed<unsigned short> phnum{0xffff};
};
struct section {
    packed<unsigned> info{70000};
};

template <class E> struct file {
    E h;
    unsigned real(const section *s)
    {
        return h.phnum == 0xffff ? s->info : h.phnum;
    }
    unsigned real_mixed(bool b) { return b ? h.phnum : 5u; }
};

int main()
{
    section s;
    file<header> f;
    if (f.real(&s) != 70000)
        return 1;
    f.h.phnum = packed<unsigned short>(3);
    if (f.real(&s) != 3)
        return 2;
    if (f.real_mixed(true) != 3 || f.real_mixed(false) != 5)
        return 3;
    return 0;
}
