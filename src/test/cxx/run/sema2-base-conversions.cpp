/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [conv.ptr]/3 and [dcl.init.ref]/5: a pointer to a derived class
   converted to one to its base (adjusted by the base's offset, null kept
   null), a reference to a base bound to the base class subobject, and
   overload resolution ranking such a binding a Conversion */
struct A { int a; };
struct B { int b; int get() const { return b; } };
struct C : A, B { int c; };
static_assert(sizeof(C) == 12);
int read_b(const B &b) { return b.b; }
int read_b_ptr(const B *b) { return b->b; }
/* [conv.ptr]/3: "The null pointer value is converted to the null pointer
   value of the destination type" */
bool is_null(const B *b) { return !b; }
int pick(const B &) { return 1; }
int pick(const C &) { return 2; }
void set_b(B &b, int v) { b.b = v; }
int main()
{
    C c;
    c.a = 1;
    c.b = 2;
    c.c = 3;
    B *p = &c;
    int r = (p->b - 2) + (read_b(c) - 2) * 2 + (read_b_ptr(&c) - 2) * 4;
    C *none = 0;
    r = r + (1 - is_null(none)) * 8;
    set_b(c, 7);
    r = r + (c.b - 7) * 16 + (c.get() - 7) * 32 + (pick(c) - 2) * 64;
    B &bref = c;
    bref.b = 9;
    A *ap = &c;
    r = r + (c.b - 9) * 128 + (ap->a - 1) * 256;
    return r != 0; /* (an exit status keeps eight bits) */
}
