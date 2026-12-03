/* cxx-run-flags: -std=c++17 */
/* [temp.over.link]/5: an out-of-class definition of a member function
   template whose return type is decltype of an expression holding a
   template-id matches its declaration (llvm's JITDylib::withLinkOrderDo) */
template <class T> T &&make();
struct holder {
    template <typename F> auto with(F &&f) -> decltype(f(make<const int &>()));
    int value = 3;
};
template <typename F>
auto holder::with(F &&f) -> decltype(f(make<const int &>()))
{
    return f(value);
}
static int minus_three(const int &x) { return x - 3; }
int main()
{
    holder h;
    return h.with(minus_three);
}
