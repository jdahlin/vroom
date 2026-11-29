/* [temp.deduct.decl]/1: an explicit instantiation naming one of two function
   templates whose parameter types differ only by a non-deduced context
   ([temp.deduct.type]/5.1): the specialization's function type shall be the
   declared one (libc++'s operator+ for const C* and type_identity_t<...>). */
template <class T> struct id { using type = T; };
template <class T> using type_identity_t = typename id<T>::type;
template <class C> struct sv {
    const C *p;
    sv(const C *q) : p(q) {}
};
template <class C> struct str {
    const C *p;
};
template <class C> int op(const C *, const str<C> &) { return 0; }
template <class C> int op(type_identity_t<sv<C>>, const str<C> &) { return 2; }
template int op<char>(const char *, const str<char> &);
int main()
{
    str<char> s{"a"};
    return op<char>("x", s);
}
