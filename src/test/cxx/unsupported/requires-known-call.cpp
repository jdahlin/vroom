/* cxx-unsupported: lowering */
/* [impl.clang] a call or a member of a known specialization in a
   requires-clause is named by its symbol (L _Z <encoding> E): not yet, and no
   other symbol is given */
template <class T> constexpr bool truth() { return true; }
template <class T> struct is {
    static constexpr bool value = true;
};
template <class T> int call(T *) requires(truth<int>()) { return 0; }
template <class T> int member(T *) requires(is<int>::value) { return 0; }
int use_call(int *p) { return call(p); }
int use_member(int *p) { return member(p); }
