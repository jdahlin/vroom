/* [basic.lookup.elab]: an elaborated name already declared, in a
   mem-initializer: no declaration needed there */
namespace n {
class E { public: int v = 3; };
struct F {
    template <class T> int make() { return T().v; }
    int a;
    F() : a(make<class E>()) {}
};
}
int main() { n::F f; return f.a != 3; }
