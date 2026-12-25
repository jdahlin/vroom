/* cxx-run-flags: -std=c++20 */
// [class.temporary]/6: "A temporary object bound to a reference element of an
// aggregate of class type initialized from a parenthesized expression-list
// persists until the completion of the full-expression".
int ended;
struct Counted {
    int n;
    Counted(int n) : n(n)
    {
    }
    ~Counted()
    {
        ended++;
    }
};
struct A {
    const Counted &r;
};
struct B {
    A a;
    int k;
};

int main()
{
    B from_cast{A(1), 2};
    if (ended != 1)
        return 1;
    A direct(3);
    if (ended != 2)
        return 2;
    B braced{{1}, 2};
    if (ended != 2)
        return 3;
    return from_cast.k + braced.k + braced.a.r.n != 5;
}
