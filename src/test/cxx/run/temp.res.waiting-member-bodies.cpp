//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* [temp.res]/8, [temp.inst]/4: the body of a member function of a class
   template is analysed for the first specialization that needs it: one
   defined in the class or after it, a member template's, a nested class's,
   a constructor with its mem-initializers, an explicit instantiation's and
   one a constant expression calls */
//% flags -std=c++20
int pick(int) { return 1; }
template <class T> struct Box {
    T held;
    constexpr explicit Box(T v) : held(v) {}
    int inside() const { return pick(1.5) + int(sizeof(T)); }
    int outside() const;
    template <class U> int both(U u) const { return int(sizeof(T) + sizeof(u)); }
    constexpr int constant() const { return 7; }
    struct Inner {
        int deep();
    };
    static int never() { return T::no_such_member; }
};
template <class T> int Box<T>::outside() const { return pick(2.5) + held; }
template <class T> int Box<T>::Inner::deep() { return pick(3.5) + 4; }
int pick(double) { return 100; }
template <class T> struct Whole {
    int value() { return pick(1); }
};
template struct Whole<char>;
static_assert(Box<int>(0).constant() == 7);
int main()
{
    Box<char> b(2);
    if (b.inside() != 2 || b.outside() != 3)
        return 1;
    if (b.both(1LL) != 9 || Box<char>::Inner().deep() != 5)
        return 2;
    return Whole<char>().value() != 1;
}
