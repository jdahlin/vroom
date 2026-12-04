/* [abi:closure-types] [abi:mangling-scope] a closure type in the default
   argument of a member function (template) named by the specialization
   that takes it as a template argument (llvm's function_ref<...>(Callable &&)
   with a lambda default argument): "d [<number>] _" before its name, none
   for a member template defined outside its class, which is numbered when
   inline and else unique to the translation unit, $_N [impl.clang] */
template <class C> int call(C c) { return c(1); }
struct M {
    int plain_out(int v = call([](int a) { return a; })) const;
    int plain_in(int v = call([](int a) { return a + 1; })) const { return v; }
    template <class T> int t_out(T t, int v = call([](int a) { return a + 2; })) const;
    template <class T> int t_in(T t, int v = call([](int a) { return a + 3; })) const { return v; }
    template <class T> int t_inl(T t, int v = call([](int a) { return a + 4; })) const;
};
int M::plain_out(int v) const { return v; }
template <class T> int M::t_out(T t, int v) const { return v + sizeof(t); }
template <class T> inline int M::t_inl(T t, int v) const { return v + sizeof(t); }
template <class T> struct S {
    int mem_in(int v = call([](int a) { return a + 6; })) const { return v; }
    template <class U> int t_out(U u, int v = call([](int a) { return a + 9; })) const;
};
template <class T> template <class U> int S<T>::t_out(U u, int v) const { return v; }
int use()
{
    M m;
    S<int> s;
    return m.plain_out() + m.plain_in() + m.t_out(1) + m.t_in(1) + m.t_inl(1) + s.mem_in() + s.t_out(1);
}
// MANGLE: _Z4callIZNK1M9plain_outEiEd_UliE_EiT_
// MANGLE: _Z4callIZNK1M8plain_inEiEd_UliE_EiT_
// MANGLE: _Z4callIZNK1M5t_outIiEEiT_iE3$_0EiS2_
// MANGLE: _Z4callIZNK1M4t_inIiEEiT_iEd_UliE_EiS2_
// MANGLE: _Z4callIZNK1M5t_inlIiEEiT_iEUliE_EiS2_
// MANGLE: _Z4callIZNK1SIiE6mem_inEiEd_UliE_EiT_
// MANGLE: _Z4callIZNK1SIiE5t_outIiEEiT_iEd_UliE_EiS3_
