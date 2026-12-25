/* [impl.clang]: a call and a member of a known specialization in a
   requires-clause are named by their symbols (L _Z <encoding> E) */
//% flags -std=c++20
template <class T> constexpr bool truth() { return true; }
template <class T> struct is {
    static constexpr bool value = true;
};
template <class T> int call(T *) requires(truth<int>()) { return 0; }
template <class T> int member(T *) requires(is<int>::value) { return 0; }
int use_call(int *p) { return call(p); }
int use_member(int *p) { return member(p); }
int main()
{
    int i = 0;
    return use_call(&i) + use_member(&i);
}
