// [class.base.init]/6: a delegating constructor naming its own class by a
// template-id (libc++'s numpunct_byname<char>(const string&, size_t)).
template <class T> struct N {
    int v;
    N(const T *p, int r) : v(r + (p != 0)) {}
    N(const int &nm, int r);
};
template <> struct N<char> {
    int v;
    N(const char *p, int r) : v(r + (p != 0)) {}
    N(const int &nm, int r);
};
N<char>::N(const int &nm, int r) : N<char>("x", r + nm) {}
int main() { N<char> n(2, 3); return n.v == 6 ? 0 : 1; }
