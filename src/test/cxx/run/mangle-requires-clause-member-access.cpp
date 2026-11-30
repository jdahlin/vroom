/* [abi:expressions] a member access and a member function call on a
   template parameter in a requires-clause: dt <expression> <source-name>,
   cl dt ... E (V8's ExternalPointerMember<kTagRange>::store). */
enum Tag { A = 1, B = 2 };
struct Range {
    Tag first, last;
    constexpr int Size() const { return last - first + 1; }
};
template <Range R> struct M {
    int x;
    template <Tag t> void store(int v) { x = v + t; }
    void store(int v) requires(R.Size() == 1) { store<R.first>(v); }
    int first() requires(R.first == A) { return x; }
};
int main()
{
    M<Range{A, A}> m;
    m.store(3);
    return !(m.first() == 4);
}
