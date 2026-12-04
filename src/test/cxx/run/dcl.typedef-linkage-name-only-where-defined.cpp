/* [dcl.typedef]/9: only a typedef declaration that defines an unnamed
   enumeration (or class) gives it a name for linkage purposes.
   googletest's UniversalPrint<T> declares `typedef T T1;`: instantiated
   for two unnamed enumerations of a namespace (LLVM's ELF.h relocation
   types) it named both T1, and the specializations taking them had one
   symbol (ELFTest.cpp: "invalid symbol redefinition") */
extern "C" int printf(const char *, ...);

namespace elf {
enum { R_VE_NONE = 0, R_VE_RELATIVE = 7 };
enum { R_LARCH_NONE = 0, R_LARCH_RELATIVE = 3 };
} // namespace elf

template <typename T> struct Printer {
    static int print(const T &value) { return static_cast<int>(value) * 10; }
};

template <typename T> int universal_print(const T &value)
{
    typedef T T1;
    return Printer<T1>::print(value);
}

int main()
{
    int first = universal_print(elf::R_VE_RELATIVE);
    int second = universal_print(elf::R_LARCH_RELATIVE);
    printf("%d %d\n", first, second);
    return 0;
}
