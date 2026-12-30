/* [temp.deduct]/8: a default template argument that cannot be formed drops the
   candidate that needs it, not one that is given another argument */
template <class T, class U = typename T::type> struct D { static const int v = 1; };
template <class T> struct Is { static const int v = 0; };
struct Has { typedef int type; };
template <class T> int pick(D<T>*) { return 1; }
template <class T> int pick(...) { return 2; }
template <class T> int pick2(D<T, char>*) { return 3; }
template <class T> int pick2(...) { return 4; }
template <class T, class U = T&> using AL = D<T, U>;
template <class T> int pick3(AL<T>*) { return 5; }
template <class T> int pick3(...) { return 6; }
int main() {
  if (pick<int>(0) != 2 || pick<Has>(0) != 1) return 1;
  if (pick2<int>(0) != 3) return 2;
  if (pick3<void>(0) != 6 || pick3<int>(0) != 5) return 3;
  return 0;
}
