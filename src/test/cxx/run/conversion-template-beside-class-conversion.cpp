/* a conversion template supplies the pointer a comparison needs beside a
   conversion to a class (harfbuzz hb_array_t) */
template <class T> struct arr {
  T *z;
  operator arr<const T> () { arr<const T> r = {z}; return r; }
  template <class U> operator U *() const { return z; }
  bool operator==(const arr &o) const;
};
int main() { const unsigned char c = 0; arr<const unsigned char> a = {&c}; const unsigned char *p = &c; return !(a == p); }
