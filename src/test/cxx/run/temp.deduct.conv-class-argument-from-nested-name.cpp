/* cxx-run-flags: -std=c++20 */
/* [temp.deduct.conv], [temp.deduct.type]/5.1: a conversion function template
   whose return type is a class template specialization with a second
   argument that is a dependent member of its first (ConstOrV<U,
   typename traits<U>::constexpr_type>): U is deduced from the first, the
   second is a non-deduced context (V8's Var<T>::operator ConstOrV<U>()
   passed to Assembler::UintPtrLessThan(ConstOrV<WordPtr>, ...)). */
struct WordPtr {};
template <class T> struct V {
    int tag = 1;
};
template <class T> struct traits;
template <> struct traits<WordPtr> {
    using constexpr_type = long;
};
template <class T, class C = typename traits<T>::constexpr_type> struct ConstOrV {
    int tag;
    ConstOrV(V<T> v) : tag(v.tag + 10) {}
    ConstOrV(C) : tag(0) {}
};
template <class T> constexpr bool exists_v = true;
template <class T> struct Var {
    template <class U>
    operator ConstOrV<U>() const
        requires(exists_v<U>)
    {
        return V<U>{};
    }
};
struct Asm {
    int Less(ConstOrV<WordPtr> a, ConstOrV<WordPtr> b) { return a.tag * 100 + b.tag; }
};

int main()
{
    Asm a;
    Var<WordPtr> r;
    V<WordPtr> l;
    return a.Less(r, l) == 1111 ? 0 : 1;
}
