// [class.mem]/6: the default argument of a member template class's deduction
// guide waits for the class
#include <stdio.h>
struct A {
    template <class T> struct B {
        int size;
        B(T, int) : size(sizeof(T)) {}
        template <class U> B(U) : size(100 + sizeof(T)) {}
    };
    B(int, int = later) -> B<short>;
    B(char, int = sizeof(A)) -> B<double>;
    template <class V> B(V *, int = later) -> B<V>;
    static constexpr int later = 3;
};
int main() {
    A::B b(1);
    A::B c('c');
    char d = 0;
    A::B e(&d);
    printf("%d %d %d\n", b.size, c.size, e.size);
}
