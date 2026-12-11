/* a default argument names what was declared before it: a later parameter
   of the same name does not hide the type ([basic.scope.pdecl]) */
typedef int T;

struct S {
    int f(int a = sizeof(T), int T = 0)
    {
        return a + T;
    }
};

int main()
{
    S s;
    return s.f() != 4;
}
