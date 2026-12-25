/* cxx-run-flags: -std=c++20 */
/* [class.qual], [temp.expl.spec]/7: a member defined through an alias of an explicit specialization looks its names up in
   that specialization */
template <class A, class B> struct Traits;
template <class A, class B> struct General {
    using Input = char;
};
struct View {
};
template <class T> struct Box {
    T t;
};
template <> struct Traits<View, Box<int>> {
    using Input = Box<int>;
    static int get(Input &b);
    static int twice(const Input &b);
    static Box<int> copy(Input &b);
};
template <> struct General<View, int> {
    using Input = long;
    static int size(Input);
};
using Own = Traits<View, Box<int>>;
int Own::get(Input &b)
{
    return b.t;
}
int Own::twice(const Input &b)
{
    return 2 * b.t;
}
Box<int> Own::copy(Input &b)
{
    return b;
}
typedef General<View, int> Typed;
int Typed::size(Input i)
{
    return sizeof(i);
}
int main()
{
    Box<int> b{4};
    return Own::get(b) + Own::twice(b) + Own::copy(b).t + Typed::size(1) != 16 + int(sizeof(long));
}
