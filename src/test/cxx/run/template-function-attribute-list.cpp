// [temp.fct], [dcl.attr.grammar]/6: attributes between a function template's
// template-head and its declaration, one list of a standard and a clang
// attribute (googletest's deprecated DoAll with clang::annotate)
template <typename T> struct Decay { using type = T; };

template <typename A>
[[deprecated("single"), clang::annotate("inline-me")]]
typename Decay<A>::type pick(A &&a)
{
    return a;
}

template <typename... A>
int count(A &&...)
{
    return static_cast<int>(sizeof...(A));
}

int main()
{
    if (pick(7) != 7)
        return 1;
    if (count(1, 2, 3) != 3)
        return 2;
    return 0;
}
