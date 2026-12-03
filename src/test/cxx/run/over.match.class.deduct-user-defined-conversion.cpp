// [over.match.class.deduct]: a guide's parameter of non-deduced type takes
// an argument by a user-defined conversion, as a function template's does
// (LLVM's ArrayRef(base() + off, EShdr->sh_size), a packed endian integer).
typedef unsigned long size_t;
template <class T> struct AR {
  AR(const T *d, size_t n) : d(d), n(n) {}
  template <size_t N> AR(const T (&a)[N]) : d(a), n(N) {}
  const T *d; size_t n;
};
template <class T> AR(const T *, size_t) -> AR<T>;
struct P { unsigned long v; operator unsigned long() const { return v; } };
int main() { unsigned char b[4] = {}; P p{3}; auto r = AR((const unsigned char *)b, p); return r.n == 3 ? 0 : 1; }
