// [basic.scope.pdecl]/9: a template parameter is declared after its complete
// template-parameter: its default argument can name a template it hides later
template <int F> struct IsFloat {
    static const bool value = F > 1;
};
template <int F, bool IsFloat = IsFloat<F>::value, bool Other = !IsFloat>
struct Type {
    typedef int type;
};
template <int F> struct Type<F, true, false> {
    typedef char type;
};
template <int F> int size()
{
    typedef typename Type<F>::type T;
    return sizeof(T);
}
int main() { return size<2>() != 1 || size<0>() != sizeof(int); }
