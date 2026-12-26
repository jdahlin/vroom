/* __declspec(empty_bases) and [[msvc::no_unique_address]]; the standard's attribute does nothing here.
   (cl.exe 19.52's; clang has other places for some of these: SPEC-msvc-layout.md) */
struct E {};
struct F {};
struct G {};

struct Default : E, F { int x; };
struct __declspec(empty_bases) Packed : E, F { int x; };
static_assert(sizeof(Default) == 8 && __builtin_offsetof(Default, x) == 4);
static_assert(sizeof(Packed) == 4 && __builtin_offsetof(Packed, x) == 0);
template <class T> struct __declspec(empty_bases) PackedOf : E, F { T x; };
static_assert(sizeof(PackedOf<int>) == 4);

struct Member { int x; [[msvc::no_unique_address]] E e; };
struct Standard { int x; [[no_unique_address]] E e; };
struct Same { [[msvc::no_unique_address]] E e; [[msvc::no_unique_address]] E f; int x; };
struct Distinct { [[msvc::no_unique_address]] E e; [[msvc::no_unique_address]] F f; int x; };
template <class T> struct Of { T x; [[msvc::no_unique_address]] E e; };
static_assert(sizeof(Member) == 4 && __builtin_offsetof(Member, e) == 0);
static_assert(sizeof(Standard) == 8 && __builtin_offsetof(Standard, e) == 4);
static_assert(sizeof(Same) == 4 && __builtin_offsetof(Same, f) == 1);
static_assert(sizeof(Distinct) == 4 && __builtin_offsetof(Distinct, f) == 0);
static_assert(sizeof(Of<int>) == 4);

/* with a type that is there already it goes past the others, else to the first member */
struct Int { int i; };
struct AtFirst { char c; int b; [[msvc::no_unique_address]] E e; };
struct Repeated { int b; [[msvc::no_unique_address]] E e; [[msvc::no_unique_address]] E f; int c; };
struct BehindBase : Int { [[msvc::no_unique_address]] E e; int c; };
static_assert(sizeof(AtFirst) == 8 && __builtin_offsetof(AtFirst, e) == 0);
static_assert(sizeof(Repeated) == 8 && __builtin_offsetof(Repeated, f) == 4 && __builtin_offsetof(Repeated, c) == 4);
static_assert(sizeof(BehindBase) == 8 && __builtin_offsetof(BehindBase, e) == 4 && __builtin_offsetof(BehindBase, c) == 4);

/* behind a bit-field, a base's too, it takes room */
struct Bits { int b : 3; };
struct BehindBits { int b : 3; [[msvc::no_unique_address]] E e; [[msvc::no_unique_address]] E f; char c; };
struct BehindBaseBits : Bits { [[msvc::no_unique_address]] E e; char c; };
struct BeforeBits { [[msvc::no_unique_address]] E e; int b : 3; [[msvc::no_unique_address]] E f; };
static_assert(sizeof(BehindBits) == 8 && __builtin_offsetof(BehindBits, c) == 6);
static_assert(sizeof(BehindBaseBits) == 8 && __builtin_offsetof(BehindBaseBits, c) == 5);
static_assert(sizeof(BeforeBits) == 12 && __builtin_offsetof(BeforeBits, f) == 8);

/* a class of such members alone is an empty base */
struct Alone { [[msvc::no_unique_address]] E e; [[msvc::no_unique_address]] F f; };
struct OfAlone : Alone { int a; };
struct Two { [[msvc::no_unique_address]] E e; [[msvc::no_unique_address]] E f; };
struct OfTwo : Two { char a; };
struct AloneMember { int a; [[msvc::no_unique_address]] Alone m; };
static_assert(sizeof(Alone) == 1 && sizeof(OfAlone) == 4 && sizeof(AloneMember) == 4);
static_assert(sizeof(Two) == 2 && __builtin_offsetof(OfTwo, a) == 2);

/* the vbptr goes behind the furthest base, and no byte is between a class with empty_bases and the base before */
struct V { virtual void f(); };
struct __declspec(empty_bases) Furthest : V, E, virtual Int { int x; };
struct __declspec(empty_bases) Leads : E, F {};
struct AfterEmpty : G, Leads { char c; };
static_assert(sizeof(Furthest) == 32 && __builtin_offsetof(Furthest, x) == 16);
static_assert(sizeof(AfterEmpty) == 1);

/* what a header asks */
#ifdef __clang__
static_assert(__has_declspec_attribute(empty_bases) == 1);
#endif
#if __has_cpp_attribute(msvc::no_unique_address) != 201803
#error msvc::no_unique_address
#endif
#if __has_cpp_attribute(no_unique_address)
#error no_unique_address
#endif
