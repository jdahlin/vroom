// COVER x86_64: y=70
// COVER aarch64: y=80
/* A store's value converted after a variable is assigned keeps that variable's location: the
 * builder puts the trunc of *p right after its load only when no debug note was made since, so
 * y = x + 1's note is not emitted before its value exists (CodeRabbit on #1186). */
extern void sink(int);
void f(int *a, int i, volatile long *p, int x)
{
    int y = 0;
    a[(y = x + 1, i)] = *p;
    sink(y);
}
