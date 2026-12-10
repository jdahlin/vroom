// [class.mem]/6: a friend definition's default argument is in a
// complete-class context: it names a member declared after the friend.
const int value = 3;

struct A {
    friend int f(A, int n = value) { return n; }
    static const int value = 7;
};

template <class T>
struct B {
    friend int g(B, int n = value) { return n; }
    static const int value = 11;
};

int main()
{
    if (f(A()) != 7 || g(B<int>()) != 11)
        return 1;
    return 0;
}
