/* a calling convention before the * of an abstract declarator in a parameter (the UCRT's
   int __cdecl atexit(void (__cdecl*)(void)) in <stdlib.h>) is a nested declarator, not a parameter list */
typedef int (__cdecl *Callback)(void);
static int seven(void) { return 7; }
int __cdecl take(void (__cdecl *)(void));
int __cdecl take2(int (__cdecl*)(int), int);
int take(void (*)(void)) { return 3; }
int take2(int (*f)(int), int x) { return f(x); }
static int twice(int x) { return 2 * x; }
static void nothing(void) {}
int main()
{
    Callback c = seven;
    if (c() != 7 || take(nothing) != 3 || take2(twice, 4) != 8)
        return 1;
    return 0;
}
