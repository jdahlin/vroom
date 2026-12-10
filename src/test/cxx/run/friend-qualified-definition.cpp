namespace N {
struct A {
    friend int f();
};
}
int N::f() { return 7; }
int g() { return N::f(); }
int main() { if (g() != 7)
        return 1;
    return 0; }
