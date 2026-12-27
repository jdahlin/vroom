// [temp.param]/14: a redeclaration of an alias template that leaves out the
// default argument the first declaration has (WebKit's ObjectIdentifier)
template <class T, class R = long> struct identifier { R r; };
struct tag;
template <class T, class R = char, int N = 2> using id = identifier<T, R>;
template <class T, class R, int N> using id = identifier<T, R>;

int main()
{
    return sizeof(id<tag>) + sizeof(id<tag, short>) - 3;
}
