/* [class.temporary]/4: a discarded prvalue of a class with a destructor is
   a temporary that the end of the full-expression destroys, in reverse
   order of construction. */
int order[4];
int count;
struct A {
    ~A() { order[count++] = 1; }
};
struct B {
    ~B() { order[count++] = 2; }
};
void f()
{
    A(), B();
}
int main()
{
    f();
    if (count != 2)
        return 1;
    if (order[0] != 2 || order[1] != 1)
        return 2;
    return 0;
}
