/* [temp.func.order], [temp.deduct.call]/4.3: specializations of template
   template-parameters ordered against others, and deduced from a base or
   failing */
template <class T> struct Handle { int v; };
struct Name {}; struct Other {};
struct D : Handle<Name> {};
template <template <class> class H> int key(H<Name> h) { return 1; }
template <class T, template <class> class H> int key(H<T> h) { return 2; }
template <class T> int k2(Handle<T> h) { return 3; }
template <class T, template <class> class H> int k2(H<T> h) { return 4; }
int main() {
    Handle<Name> a{0}; Handle<Other> b{0}; D d{};
    return key(a) != 1 || key(b) != 2 || k2(a) != 3 || key(d) != 1;
}
