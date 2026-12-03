// [namespace.udir]/6, [temp.arg.explicit]: a call encodeCrel<B>(x) names a function
// template of the global namespace and one of a namespace a using-directive
// nominates; each takes the explicit template argument (LLVM ELFObject.cpp)
namespace ELF {
template <bool Is64> struct Crel {
    int off;
};
template <bool Is64, class RelocsTy, class F>
int encodeCrel(int &os, RelocsTy relocs, F toCrel)
{
    int n = 0;
    for (int r : relocs)
        n += toCrel(r).off;
    os = n;
    return n;
}
} // namespace ELF
using namespace ELF;
struct Reloc {
    int off;
};
struct Arr {
    int v[3];
    const int *begin() const { return v; }
    const int *end() const { return v + 3; }
};
struct Section {
    Arr relocs;
};

template <bool Is64> static int encodeCrel(Arr relocs)
{
    int os = 0;
    ELF::encodeCrel<Is64>(os, relocs, [&](int r) {
        return ELF::Crel<Is64>{r};
    });
    return os;
}

struct Sizer {
    template <class ELFT> int visit(Section &sec);
};
template <bool B> struct Traits {
    static const bool Is64Bits = B;
};
template <class ELFT> int Sizer::visit(Section &sec)
{
    return encodeCrel<ELFT::Is64Bits>(sec.relocs);
}
int main()
{
    Section s = {{{1, 2, 3}}};
    Sizer z;
    if (z.visit<Traits<true>>(s) != 6)
        return 1;
    return 0;
}
