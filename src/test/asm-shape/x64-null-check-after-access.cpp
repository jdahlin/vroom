/* A pointer that was read through is not null: `delete p` after a read of *p, a cast to a second
 * base class, a checked argument inlined where the caller used it.  Each kept a test and a branch
 * (vir/pass/null-checks.cpp).  A check that comes before the access stays.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-TEXT: read_then_checked: testq
 * NO-TEXT: read_then_deleted: testq
 * NO-TEXT: second_base: testq
 * TEXT: checked_then_read: testq\t%rdi, %rdi
 */
extern "C" {
void g();
struct A { int a; };
struct B { int b; };
struct C : A, B { int c; };

int read_then_checked(A *p)
{
    int x = p->a;
    if (p)
        g();
    return x;
}
int read_then_deleted(A *p)
{
    int x = p->a;
    delete p;
    return x;
}
void take(B *);
int second_base(C *p)
{
    int x = p->c;
    take(p);
    return x;
}
int checked_then_read(A *p)
{
    if (p)
        return p->a;
    return 0;
}
}
