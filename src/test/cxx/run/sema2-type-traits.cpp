/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [ext:clang_type_traits] traits as values: constants of type bool
   (std::size_t for __array_rank) in a function's body, a variable's
   initializer and a static_assert.  The exit status is the number of
   wrong values */
struct Pod {
    int a;
    double b;
};
struct Mixed {
    int a;

  private:
    int b;
};
constexpr bool pod = __is_pod(Pod);
const unsigned long rank = __array_rank(int[2][3][4]);
static_assert(__is_standard_layout(Pod));
static_assert(!__is_standard_layout(Mixed));
int wrong()
{
    int count = (__is_same(int, int) != 1) + (__is_same(int, long) != 0);
    count = count + (rank != 3) + (pod != true);
    bool aggregate = __is_aggregate(Mixed);
    count = count + aggregate + !__is_trivially_copyable(Mixed);
    count = count + (__array_rank(int) != 0) + __is_reference(Pod);
    return count;
}
int main()
{
    return wrong();
}
