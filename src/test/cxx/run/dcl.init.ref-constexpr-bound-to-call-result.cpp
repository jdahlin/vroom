/* [dcl.init.ref]/5.1, [expr.const]/13: a constexpr reference bound to the
   glvalue a call of a function returning a reference gives
   ([expr.call]/14) designates an object of static storage duration, as
   LLVM's `static constexpr const ArchInfo &X = ArchInfos[0]` over a
   constexpr array's operator[]
   cxx-run-symbols-differ: lowering initializes these references by the
   call at run time; clang folds them to the object's address */
struct Info {
    int a;
    int b;
};
template <class T, unsigned N> struct Arr {
    T v[N];
    constexpr const T &operator[](unsigned i) const { return v[i]; }
    constexpr const T &first() const { return v[0]; }
};
static constexpr Arr<Info, 2> Infos = {{{1, 2}, {3, 4}}};
static constexpr const Info &First = Infos[0];
static constexpr const Info &Second = Infos[1];
static constexpr const Info &Front = Infos.first();
static_assert(Second.b == 4, "");
static_assert(&Front == &First, "");

int main()
{
    if (First.a != 1 || Second.a != 3 || &Front != &Infos.v[0])
        return 1;
    return 0;
}
