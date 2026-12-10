/* cxx-run-flags: -std=c++98 -Wno-c++11-extensions */
/* [class.copy.elision]/3 as clang applies it: a returned local of a derived
   class takes the constructor from an rvalue of its base */
struct Base {
};
struct D : Base {
};
struct R {
    int which;
    R(R &&o) : which(o.which) {}
    R(D &) : which(1) {}
    R(Base &&) : which(2) {}
};
R f(D d) { return d; }
int main() { return f(D()).which == 2 ? 0 : 1; }
