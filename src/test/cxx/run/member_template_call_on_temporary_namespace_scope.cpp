// a member function template called on an aggregate temporary in a
// namespace-scope initializer ([class.temporary]/4)
struct A {
    int v;
    template <class T> int get(T x) { return v + x; }
};
int r = A{3}.get(4);
int s = A{5}.get(1.0);
int main() { return (r == 7 ? 0 : 1) + (s == 6 ? 0 : 2); }
