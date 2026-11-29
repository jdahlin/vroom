/* [ext:gnu_attributes] noreturn and inlining hints repeated on a member
   function's definition or an explicit specialization, and
   no_profile_instrument_function (partition_alloc). */
extern "C" [[noreturn]] void _exit(int);
[[noreturn]] static void throw_away(int code)
{
    _exit(code);
}
struct s {
    [[noreturn]] __attribute__((noinline)) void stop(int);
    template <int N> struct q {
        void run(int &x) { x += N; }
    };
};
[[noreturn]] __attribute__((noinline)) void s::stop(int code)
{
    throw_away(code);
}
template <>
__attribute__((always_inline)) inline void s::q<2>::run(int &x)
{
    x += 40;
}
__attribute__((no_profile_instrument_function)) static int zero()
{
    return 0;
}
int main()
{
    int x = 0;
    s::q<2> two;
    two.run(x);
    s v;
    v.stop(x - 40 + zero());
}
