/* [dcl.init.list]/7, [temp.deduct]/8: libc++'s variant checks for narrowing
   with Dest[1]{declval<Source>()}, through a class's conversion function
   on declval, which is no constant expression (LLVM's
   MachineFunction::VariableDbgInfo: std::variant<int, MCRegister>) */
template <class T> T &&declval();
template <class T> struct identity { using type = T; };
template <class Dest> auto test_impl(Dest (&&)[1]) -> identity<Dest>;
template <class Dest, class Source, class = void> struct narrows { static const bool value = true; };
template <class T> struct void_t_ { using type = void; };
template <class Dest, class Source>
struct narrows<Dest, Source,
               typename void_t_<decltype(test_impl<Dest>({declval<Source>()}))>::type> {
    static const bool value = false;
};
class R {
    unsigned v;

  public:
    constexpr R(unsigned x = 0) : v(x) {}
    constexpr operator unsigned() const { return v; }
};
int main()
{
    /* unsigned to int narrows; R to unsigned does not */
    if (!narrows<int, R>::value)
        return 1;
    if (narrows<unsigned, R>::value)
        return 2;
    if (narrows<long, int>::value)
        return 3;
    return 0;
}
