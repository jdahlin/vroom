/* a class with the name of a function template in the same scope
   (cwg110): the function template hides it, an elaborated-type-specifier
   finds it */
template <typename T> int f(T t) { return t + 1; }
class f { public: int v; };
template <typename T> int f(T a, T b) { return a + b; }
class f g;
int main()
{
  g.v = 2;
  int (*h)(int) = static_cast<int (*)(int)>(f);
  if (h(g.v) + f(1, 2) != 6)
    return 1;
  return 0;
}
