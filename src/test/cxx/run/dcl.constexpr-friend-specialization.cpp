/* cxx-run-flags: -std=c++20 */
/* vtest-expect exit=0
   [dcl.constexpr]/1: a friend declaration that names a specialization of a
   function template has no constexpr or consteval to repeat, as an explicit
   specialization has none ([impl.clang]) */
template <class T> struct Owner {
    T *held;
    constexpr explicit Owner(T *p) : held(p) {}
};
template <class T, class... A> constexpr Owner<T> make_owner(A &&...a)
{
    return Owner<T>(new T(static_cast<A &&>(a)...));
}
template <class T> consteval int immediate(T) { return 5; }
template <class T> int plain(T t) { return t.secret; }
struct Maker {
    template <class T> constexpr int member(T t) const { return t.secret + 1; }
};

class Hidden {
    friend Owner<Hidden> make_owner<Hidden>(int &&);
    friend int immediate<Hidden>(Hidden);
    friend constexpr int plain<Hidden>(Hidden);
    friend int Maker::member<Hidden>(Hidden) const;
    explicit Hidden(int value) : secret(value) {}
    int secret;
};

template <class T> class Box {
    friend Owner<Box> make_owner<Box>(T &&);
    explicit Box(T value) : secret(value) {}

  public:
    T secret;
};

int main()
{
    Owner<Hidden> hidden = make_owner<Hidden>(7);
    int first = plain(*hidden.held);
    int second = Maker().member(*hidden.held);
    delete hidden.held;
    Owner<Box<long>> box = make_owner<Box<long>>(9L);
    long third = box.held->secret;
    delete box.held;
    if (first != 7)
        return 1;
    if (second != 8)
        return 2;
    if (third != 9)
        return 3;
    if (immediate(1) != 5)
        return 4;
    return 0;
}
