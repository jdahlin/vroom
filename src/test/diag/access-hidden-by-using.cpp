/* diag-vxx-flags: -std=c++20 */
/* [namespace.udecl]/19: a using-declaration gives the name its own access in
   the class it is in, for the classes derived from that one too */
struct Base {
    int x;
};
struct Hides : Base {
  private:
    using Base::x;
};
struct Derived : Hides {
    int get() { return x; }
};
int outside(Hides &h) { return h.x; }
