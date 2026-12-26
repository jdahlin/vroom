//% xfail when=os:darwin bug=T-darwin-vtest
/* [ext:gnu_attributes] [impl.clang] a packed class packs its members but
   one of a class type that is no POD for layout and not packed itself,
   which keeps its alignment (clang 16's Itanium ABI on Linux); and
   [abi:pod] a constructor or destructor defaulted on its first declaration
   keeps a class POD for layout, so its data size is its size and a derived
   class does not reuse its tail padding. */
#include <stddef.h>
#include <stdio.h>

struct non_pod {
  protected:
    int a;
};
struct holds_non_pod {
    char c1;
    short s1;
    char c2;
    non_pod v1;
} __attribute__((packed));

struct packed_non_pod {
  protected:
    int a;
} __attribute__((packed));
struct holds_packed_non_pod {
    char c;
    packed_non_pod v;
} __attribute__((packed));

struct pod {
    int a;
};
struct holds_pod {
    char c;
    pod v;
} __attribute__((packed));

struct defaulted_pod {
    defaulted_pod() = default;
    ~defaulted_pod() = default;
    int a;
    char c;
};
struct reuses : defaulted_pod {
    char d;
};
struct defaulted_destructor {
    ~defaulted_destructor() = default;
    int a;
    char c;
};
struct reuses_destructor : defaulted_destructor {
    char d;
};
struct provided {
    provided() {}
    int a;
    char c;
};
struct reuses_provided : provided {
    char d;
};

int main()
{
    printf("%zu %zu %zu\n", sizeof(holds_non_pod), alignof(holds_non_pod),
           offsetof(holds_non_pod, v1));
    printf("%zu %zu\n", sizeof(holds_packed_non_pod),
           alignof(holds_packed_non_pod));
    printf("%zu %zu %zu\n", sizeof(holds_pod), alignof(holds_pod),
           offsetof(holds_pod, v));
    printf("%zu %zu %zu\n", sizeof(reuses), sizeof(reuses_destructor),
           sizeof(reuses_provided));
    return 0;
}
