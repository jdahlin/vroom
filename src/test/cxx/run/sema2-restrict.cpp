/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [ext:gnu_restrict] __restrict pointers: part of the type
   (mangled r: _Z4nextPrPi), dropped from a parameter's at the top level
   ([dcl.fct]/5: copy's two declarations are one function, _Z4copyPiPKii),
   after a typedef-name, and through a reference */
void copy(int *__restrict to, const int *__restrict from, int n);
void copy(int *to, const int *from, int n)
{
    for (int i = 0; i < n; i++)
        to[i] = from[i];
}
int next(int *__restrict *p) { return *(*p)++; }
typedef int *Pointer;
int first(Pointer __restrict p, int &__restrict r) { return *p + r; }
Pointer __restrict global;
int main()
{
    int a[3], b[3];
    a[0] = 1;
    a[1] = 2;
    a[2] = 3;
    copy(b, a, 3);
    int *p = b;
    int x = next(&p);
    x += next(&p);
    global = p;
    return first(global, x) - 6;
}
