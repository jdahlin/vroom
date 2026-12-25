// an abi_tag on a class template names its specializations, those only named
// too ([abi:mangle.abi-tag])
template <class U> struct __attribute__((abi_tag("CTAG"))) Y {};
Y<int> *c() { return 0; }
template <class T> struct B {
    template <class U> struct __attribute__((abi_tag("BTAG"))) X {};
};
B<int>::X<int> *b() { return 0; }
int main() { return c() || b(); }
