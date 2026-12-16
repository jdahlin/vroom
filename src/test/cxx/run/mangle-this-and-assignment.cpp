/* this and assignments in trailing return types, mangled as clang
   (harfbuzz _dispatch and _copy) */
template <class T> T &&dv();
struct S {
  int v;
  template <class T> auto a(T x) -> decltype(this->v + x) { return v + x; }
  template <class T> auto b(T &x) -> decltype(*this, x) { return x; }
};
template <class T> auto c(T x) -> decltype(dv<T &>() = x) { static T t; t = x; return t; }
template <class T> auto d(T x) -> decltype(dv<T &>() += x, 0) { return 0; }
int main()
{
    S s{1};
    int y = 2;
    return s.a(1) + s.b(y) + c(3) + d(1) != 7;
}
