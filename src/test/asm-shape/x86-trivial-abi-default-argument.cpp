/* A default constructor's default argument of a class template with
 * trivial_abi is passed by its bytes where a base, a member, a variable or a
 * new-expression is initialized without an argument.
 *
 * Why: how the class is passed was settled only where overload resolution
 * chose a function, so a base's and a member's call passed the address of a temporary, and the
 * constructor, defined in another unit, took the address for the pointer.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-exceptions
 * TEXT: _ZN4BaseC2Ev: \tmovl\t\$0, %esi
 * NO-TEXT: _ZN4BaseC2Ev: \tleaq
 * TEXT: _ZN6MemberC2Ev: \tmovl\t\$0, %esi
 * NO-TEXT: _ZN6MemberC2Ev: \tleaq
 * TEXT: _Z8variablev: \txorl\t%esi, %esi
 * TEXT: _Z8allocatev: \txorl\t%esi, %esi
 */
template <int> struct Pointee { int a; ~Pointee(); };
template <class T> class __attribute__((trivial_abi)) Owner {
  public:
    Owner(decltype(nullptr)) {}
    Owner(Owner &&from) : held(from.held) { from.held = nullptr; }
    ~Owner() { delete held; }

  private:
    T *held = nullptr;
};
template <int N> struct Takes {
    explicit Takes(Owner<Pointee<N>> owner = nullptr);
    ~Takes();
    int x;
};
struct Base : Takes<0> { Base(); };
Base::Base() {}
struct Member { Takes<1> member; Member(); };
Member::Member() {}
void variable() { Takes<2> local; }
Takes<3> *allocate() { return new Takes<3>; }
