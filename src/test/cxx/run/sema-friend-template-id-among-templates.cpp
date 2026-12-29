/* cxx-run-flags: -std=c++20 */
/* [temp.friend]/1.1, [temp.arg.explicit]/3: a friend's template-id with
   arguments is of the function template that takes them; one of its name with
   fewer parameters is no candidate (Boost.Unordered's operator==) */
template <class K, class H> class S;
template <class K, class T, class H> class M;
template <class K, class H> bool operator==(S<K, H> const &, S<K, H> const &);
template <class K, class T, class H>
bool operator==(M<K, T, H> const &, M<K, T, H> const &);

template <class K, class H> class S
{
    int size;
    friend bool operator== <K, H>(S const &, S const &);

  public:
    S(int size) : size(size) {}
};
template <class K, class T, class H> class M
{
    int size;
    friend bool operator== <K, T, H>(M const &, M const &);

  public:
    M(int size) : size(size) {}
};
template <class K, class H> bool operator==(S<K, H> const &a, S<K, H> const &b)
{
    return a.size == b.size;
}
template <class K, class T, class H>
bool operator==(M<K, T, H> const &a, M<K, T, H> const &b)
{
    return a.size == b.size;
}

int main()
{
    S<int, char> s(1);
    S<int, char> t(2);
    M<int, long, char> m(1);
    M<int, long, char> n(2);
    return !(s == s) || s == t || !(m == m) || m == n;
}
