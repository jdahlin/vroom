// [expr.reinterpret.cast]/11 (CWG2780): a function lvalue cast to a
// reference to another function type
static int calls;
void f() { calls++; }
int main()
{
    (void)reinterpret_cast<void (&)(int)>(f);
    void (&back)() = reinterpret_cast<void (&)()>(
        reinterpret_cast<void (&)(int)>(f));
    back();
    return calls - 1;
}
