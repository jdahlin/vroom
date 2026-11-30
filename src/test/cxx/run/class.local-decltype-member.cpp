/* [expr.prim.id]/2.3: a non-static data member of the enclosing class in an
   unevaluated operand of a local class (Stockfish's nnue_architecture.h:
   typename decltype(fc_0)::OutputBuffer); no this is formed
   ([expr.prim.this]/3) */
template <class T> struct X { typedef int Out; };
struct N {
    X<int> fc_0;
    int f() {
        struct B { typename decltype(fc_0)::Out o; };
        B b; b.o = 1; return b.o;
    }
};
int main() { N n; return n.f() - 1; }
