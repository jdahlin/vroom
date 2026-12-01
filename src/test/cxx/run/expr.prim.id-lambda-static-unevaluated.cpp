// [expr.prim.id]/3: an unqualified non-static data member in an unevaluated
// operand inside a lambda inside a static member function (no enclosing this).

struct S {
    long m_column;
    static unsigned long f() {
        auto g = []() {
            using T = decltype(m_column);
            return sizeof(T);
        };
        return g();
    }
};

int main() {
    return S::f() == sizeof(long) ? 0 : 1;
}
