/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.inst]/4: a special member defaulted outside its class template is
// defined where it is used: the copy of an array of move-only objects,
// which would be deleted, is not (ANGLE's FixedVector of unique_ptrs)
struct MoveOnly {
    MoveOnly() : n(3) {}
    MoveOnly(const MoveOnly &) = delete;
    MoveOnly &operator=(const MoveOnly &) = delete;
    int n;
};
template <class T, int N> class Fixed
{
  public:
    Fixed();
    Fixed(const Fixed<T, N> &other);
    Fixed &operator=(const Fixed<T, N> &other);
    T &operator[](int i) { return s[i]; }

  private:
    T s[N];
};
template <class T, int N> Fixed<T, N>::Fixed() = default;
template <class T, int N>
Fixed<T, N>::Fixed(const Fixed<T, N> &other) = default;
template <class T, int N>
Fixed<T, N> &Fixed<T, N>::operator=(const Fixed<T, N> &other) = default;
int main()
{
    Fixed<MoveOnly, 2> a;
    Fixed<int, 2> b;
    b[0] = 1;
    b[1] = 2;
    Fixed<int, 2> c(b);
    b[1] = 5;
    c = b;
    return a[1].n + c[0] + c[1] - 9;
}
