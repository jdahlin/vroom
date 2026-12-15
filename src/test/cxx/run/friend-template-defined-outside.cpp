/* [basic.lookup.unqual]/8, [temp.friend]: a friend function template declared in a class and defined later in its
   namespace looks names up from the namespace, not from the class (libstdc++'s __try_use_facet and
   std::locale::ctype, a static member) */
template <class T> struct ctype {
    static int id() { return 5; }
};
struct locale {
    static const int ctype = 1;
    template <class F> friend int try_use(const locale &) noexcept;
};
template <class F> inline int try_use(const locale &) noexcept
{
    if (__is_same(F, ctype<char>))
        return ctype<char>::id() * 2;
    return ctype<char>::id();
}
int main()
{
    locale l;
    if (try_use<ctype<char>>(l) != 10)
        return 1;
    if (try_use<int>(l) != 5)
        return 2;
    return 0;
}
