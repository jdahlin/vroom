// Boost.Cobalt this_coro.hpp:340: a member operator new template with a body
// (placement arguments after the size), used by a new-expression.
typedef decltype(sizeof(0)) size_t;
struct R { void *allocate(size_t n) { static char buf[256]; return buf; } };
struct P {
  int v = 7;
  template <typename... Args>
  static void *operator new(const size_t size, Args &...args) {
    R r;
    return r.allocate(size);
  }
  static void operator delete(void *, const size_t) noexcept {}
};
int main()
{
    R r;
    P *p = new (r) P;
    return p->v - 7;
}
