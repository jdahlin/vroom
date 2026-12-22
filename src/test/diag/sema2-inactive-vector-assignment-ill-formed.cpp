/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.union]: no assignment through a pointer to an inactive member, a
   vector neither */
typedef int V __attribute__((vector_size(8)));
union U {
    V v;
    long x;
};
constexpr int h()
{
    U u{.x = 1};
    V *p = &u.v;
    *p = V{1, 2};
    return 0;
}
static_assert(h() == 0);
