/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_vector_size], [impl.clang]: a scalar shifted by a vector is
   converted to the type of the vector's lanes, and the result is of an
   ext_vector_type whatever the vector's is */
typedef int v4 __attribute__((vector_size(16)));
typedef int e4 __attribute__((ext_vector_type(4)));

template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;

template <class V> bool is(V v, long long a, long long b, long long c, long long d)
{
  return v[0] == a && v[1] == b && v[2] == c && v[3] == d;
}

int main()
{
  v4 v = {0, 1, 2, 3};
  e4 e = {4, 5, 6, 7};
  int s = -64;
  unsigned u = 0x80000001u;
  short h = 3;
  long long l = (1ll << 40) + 5;
  static_assert(same<decltype(s >> v), e4>);
  static_assert(same<decltype(u << e), e4>);
  static_assert(same<decltype(h << v), e4>);
  if (!is(s >> v, -64, -32, -16, -8))
    return 1;
  if (!is(u << e, 16, 32, 64, 128))
    return 2;
  /* (as int: an arithmetic shift) */
  if (!is(u >> e, -0x8000000 + 0ll, -0x4000000, -0x2000000, -0x1000000))
    return 3;
  if (!is(h << v, 3, 6, 12, 24))
    return 4;
  if (!is(l << v, 5, 10, 20, 40))
    return 5;
  return 0;
}
