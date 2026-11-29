/* [temp.explicit]/10: a member template is not part of its class's explicit
   instantiation, so its specializations are implicit ones: weak, and hidden
   by -fvisibility-inlines-hidden (libc++'s num_get<char>::__do_get_integral) */
/* cxx-run-flags: -fvisibility=hidden -fvisibility-inlines-hidden */
#define TV __attribute__((__type_visibility__("default")))
#define EV __attribute__((__visibility__("default")))
template <class C> struct TV G {
    template <class T> int tm(T t) { return static_cast<int>(t); }
    int f() { return tm(1) + tm(2L); }
};
extern template struct EV G<char>;
template struct EV G<char>;
template <class C> struct EV H {
    template <class T> int tm(T t) { return static_cast<int>(t); }
    int f() { return tm(1); }
};
template struct H<char>;
template <class C> struct TV I {
    template <class T> int tm(T t) { return static_cast<int>(t); }
};
extern template struct EV I<char>;

int main()
{
    G<char> g;
    H<char> h;
    I<char> i;
    return g.f() + h.f() + i.tm(3u) != 7;
}
