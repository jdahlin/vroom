// Visibility attributes against -fvisibility= and -fvisibility-inlines-hidden (as clang++):
// a declaration's own attribute decides; else the nearest class's or namespace's (a default
// namespace inside a hidden one is default); -fvisibility-inlines-hidden hides inline member
// functions whatever their class says, and one at namespace scope unless its namespace has an
// attribute; a specialization is no wider than its type arguments; type_visibility("default")
// does not change a member.  bench/vcc-pic.py.
namespace __attribute__((visibility("default"))) exported {
inline void inline_function() {}
void function() {}
int variable = 1;
struct S {
    void member() {}
};
} // namespace exported
namespace __attribute__((visibility("hidden"))) internal {
void function() {}
namespace __attribute__((visibility("default"))) reexported {
void function() {}
} // namespace reexported
struct __attribute__((visibility("default"))) T {
    void member() {}
};
} // namespace internal
struct __attribute__((visibility("default"))) C {
    void in_class() {}
    void out_of_line();
    static int static_member;
    virtual void v() {}
};
void C::out_of_line() {}
int C::static_member = 2;
struct D {
    __attribute__((visibility("default"))) void member() {}
    __attribute__((visibility("default"))) static int static_member;
};
int D::static_member = 3;
__attribute__((visibility("default"))) void function() {}
__attribute__((visibility("default"))) inline void inline_function() {}
struct __attribute__((type_visibility("default"))) E {
    void member() {}
};
struct H {
    void member() {}
    virtual void v() {}
};
template <class T> struct __attribute__((visibility("default"))) Box {
    void member() {}
};
template <class T> void function_template() {}
void use()
{
    exported::inline_function();
    exported::S s;
    s.member();
    internal::reexported::function();
    internal::T t;
    t.member();
    C c;
    c.in_class();
    D d;
    d.member();
    inline_function();
    E e;
    e.member();
    H h;
    h.member();
    Box<H> hidden_box;
    hidden_box.member();
    Box<C> default_box;
    default_box.member();
    function_template<C>();
    function_template<H>();
}

/* [temp.explicit] [ext:gnu_attributes]: an explicit instantiation's
   visibility("default") over the hidden template's (libc++'s extern template
   _LIBCPP_EXPORTED_FROM_ABI of a _LIBCPP_HIDDEN operator+): the specialization
   used and left to another translation unit is a default symbol */
template <class T> __attribute__((visibility("hidden"))) T hidden_template(T x)
{
    return x;
}
extern template __attribute__((visibility("default"))) int
hidden_template<int>(int);
int use_explicit() { return hidden_template(1); }
