/* which of a class's constructors and destructors cl.exe takes to run code that
   may call an overrider through a virtual base under construction, so that the
   base has a vtordisp (32 bytes with it, 24 without); clang counts every one
   declared */
struct V { virtual int f(); int v; };
struct Vd { virtual int f(); virtual ~Vd(); int v; };
struct W { W(long); W(); int w; };
struct NoDefault { NoDefault(int); int n; };

struct Defaulted : virtual V { Defaulted() = default; int f() override; };
static_assert(sizeof(Defaulted) == 24);
struct Noexcept : virtual V { Noexcept() noexcept = default; int f() override; };
static_assert(sizeof(Noexcept) == 24);
struct Explicit : virtual V { explicit Explicit() = default; int f() override; };
static_assert(sizeof(Explicit) == 24);
struct DefaultedAndAnother : virtual V { DefaultedAndAnother() = default; DefaultedAndAnother(int); int f() override; };
static_assert(sizeof(DefaultedAndAnother) == 24);
struct AnotherAndDefaulted : virtual V { AnotherAndDefaulted(int); AnotherAndDefaulted() = default; int f() override; };
static_assert(sizeof(AnotherAndDefaulted) == 24);
struct DefaultedAndCopy : virtual V { DefaultedAndCopy() = default; DefaultedAndCopy(const DefaultedAndCopy &) = default; int f() override; };
static_assert(sizeof(DefaultedAndCopy) == 24);
struct DefaultedAndTemplate : virtual V { DefaultedAndTemplate() = default; template <class U> DefaultedAndTemplate(U); int f() override; };
static_assert(sizeof(DefaultedAndTemplate) == 24);
struct DefaultedDestructor : virtual V { ~DefaultedDestructor() = default; int f() override; };
static_assert(sizeof(DefaultedDestructor) == 24);
struct BothDefaulted : virtual V { BothDefaulted() = default; ~BothDefaulted() = default; int f() override; };
static_assert(sizeof(BothDefaulted) == 24);
struct CopyAssigned : virtual V { CopyAssigned &operator=(const CopyAssigned &); int f() override; };
static_assert(sizeof(CopyAssigned) == 24);
struct Declared : virtual V { Declared(int); int f() override; };
static_assert(sizeof(Declared) == 32);
struct DefaultArgument : virtual V { DefaultArgument(int = 0); int f() override; };
static_assert(sizeof(DefaultArgument) == 32);
struct Template : virtual V { template <class U> Template(U); int f() override; };
static_assert(sizeof(Template) == 32);
struct Copy : virtual V { Copy(const Copy &) = default; int f() override; };
static_assert(sizeof(Copy) == 32);
struct CopyDeleted : virtual V { CopyDeleted(const CopyDeleted &) = delete; int f() override; };
static_assert(sizeof(CopyDeleted) == 32);
struct Move : virtual V { Move(Move &&) = default; int f() override; };
static_assert(sizeof(Move) == 32);
struct Deleted : virtual V { Deleted() = delete; int f() override; };
static_assert(sizeof(Deleted) == 32);
struct DestructorDeleted : virtual V { ~DestructorDeleted() = delete; int f() override; };
static_assert(sizeof(DestructorDeleted) == 32);
struct DestructorDeclared : virtual V { DestructorDeclared() = default; ~DestructorDeclared(); int f() override; };
static_assert(sizeof(DestructorDeclared) == 32);
struct ConstructorDeclared : virtual V { ConstructorDeclared(int); ~ConstructorDeclared() = default; int f() override; };
static_assert(sizeof(ConstructorDeclared) == 32);

/* a virtual destructor of its own takes a table pointer, 8 bytes more */
struct VirtualDefaulted : virtual V { virtual ~VirtualDefaulted() = default; int f() override; };
static_assert(sizeof(VirtualDefaulted) == 32);
struct Overrider : virtual Vd { ~Overrider() override = default; int f() override; };
static_assert(sizeof(Overrider) == 24);
struct OverriderDeclared : virtual Vd { ~OverriderDeclared() override; int f() override; };
static_assert(sizeof(OverriderDeclared) == 32);

/* defaulted after the class it is the program's; one that is deleted by what
   the class has is still defaulted; an inherited constructor is the base's */
struct Later : virtual V { Later(); int f() override; };
Later::Later() = default;
static_assert(sizeof(Later) == 32);
struct ImplicitlyDeleted : virtual V { ImplicitlyDeleted() = default; int f() override; NoDefault n; };
static_assert(sizeof(ImplicitlyDeleted) == 32);
struct Inheriting : virtual V, W { using W::W; int f() override; };
static_assert(sizeof(Inheriting) == 32);
struct InheritingAndOwn : virtual V, W { using W::W; InheritingAndOwn(int); int f() override; };
static_assert(sizeof(InheritingAndOwn) == 40);

template <class T> struct Of : virtual V { Of() = default; Of(T); int f() override; };
static_assert(sizeof(Of<int>) == 24);
template <class T> struct OfConstrained : virtual V {
    OfConstrained() requires(sizeof(T) == 1);
    OfConstrained() requires(sizeof(T) == 4) = default;
    int f() override;
};
static_assert(sizeof(OfConstrained<int>) == 24 && sizeof(OfConstrained<char>) == 24);

/* #pragma vtordisp's value for a class declared more than once: a later one
   replaces 0, and 2 replaces none (but not 1) */
#define OVERRIDES(S) : virtual V { S(); int f() override; }
#pragma vtordisp(push, 0)
struct Zero;
struct ZeroOne;
template <class T> struct ZeroOneOf;
#pragma vtordisp(pop)
struct One;
struct Befriends { template <class T> friend struct OneOf; };
template <class T> struct OnePart;
template <class T> struct OnePart<T *>;
template <class T> struct Holder { struct Member; };
struct ZeroOne OVERRIDES(ZeroOne);
template <class T> struct ZeroOneOf OVERRIDES(ZeroOneOf);
#pragma vtordisp(push, 0)
struct Zero OVERRIDES(Zero);
struct One OVERRIDES(One);
template <class T> struct OneOf OVERRIDES(OneOf);
template <class T> struct OnePart<T *> OVERRIDES(OnePart);
template <class T> struct Holder<T>::Member OVERRIDES(Member);
template <> struct OnePart<int> OVERRIDES(OnePart);
#pragma vtordisp(pop)
static_assert(sizeof(Zero) == 24 && sizeof(ZeroOne) == 32 && sizeof(One) == 32);
static_assert(sizeof(ZeroOneOf<int>) == 32 && sizeof(OneOf<int>) == 32 && sizeof(OnePart<int *>) == 32);
static_assert(sizeof(Holder<int>::Member) == 32 && sizeof(OnePart<int>) == 24);
#pragma vtordisp(push, 2)
struct Two;
struct OneTwo : virtual V {};
#pragma vtordisp(pop)
struct Two : virtual V {};
static_assert(sizeof(Two) == 32 && sizeof(OneTwo) == 32);
struct NoneThenTwo;
#pragma vtordisp(push, 1)
struct OneThenTwo;
#pragma vtordisp(pop)
#pragma vtordisp(push, 2)
struct NoneThenTwo : virtual V {};
struct OneThenTwo : virtual V {};
#pragma vtordisp(pop)
static_assert(sizeof(NoneThenTwo) == 32 && sizeof(OneThenTwo) == 24);

/* a macro's value; push alone saves the one in force */
#define NONE 0
#pragma vtordisp(push)
#pragma vtordisp(NONE)
struct ByMacro OVERRIDES(ByMacro);
#pragma vtordisp(pop)
struct AfterPop OVERRIDES(AfterPop);
static_assert(sizeof(ByMacro) == 24 && sizeof(AfterPop) == 32);

/* a union of nothing but empty members that share their places has no bytes
   either */
#define SHARES [[msvc::no_unique_address]]
struct E {};
struct F {};
union UnionOfOne { SHARES E e; };
union UnionOfTwo { SHARES E e; SHARES F f; };
union UnionOfMore { SHARES E e; char c; };
struct HoldsOne { SHARES UnionOfOne u; char c; };
struct HoldsTwo { SHARES UnionOfTwo u; char c; };
struct HoldsMore { SHARES UnionOfMore u; char c; };
struct AfterInt { int i; SHARES UnionOfOne u; SHARES UnionOfTwo v; };
static_assert(sizeof(HoldsOne) == 1 && sizeof(HoldsTwo) == 1 && sizeof(HoldsMore) == 2);
static_assert(sizeof(AfterInt) == 8 && __builtin_offsetof(AfterInt, u) == 0 && __builtin_offsetof(AfterInt, v) == 4);
