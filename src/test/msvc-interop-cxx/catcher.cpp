#include <stdio.h>
struct Point { int x; double y; };
enum Color { Red, Green };
void throw_int(); void throw_point(); void throw_color(); void throw_double(); void throw_pointer(); void throw_dog();
struct Animal { int legs; virtual ~Animal() {} virtual int id() const { return 1; } };
struct Dog : Animal { int tail; Dog() { legs = 4; tail = 3; } int id() const override { return 2; } };
int main()
{
    int bad = 0;
    try { throw_int(); bad |= 1; } catch (int v) { if (v != 42) bad |= 1; }
    try { throw_point(); bad |= 2; } catch (Point p) { if (p.x != 7 || p.y != 2.5) bad |= 2; }
    try { throw_color(); bad |= 4; } catch (Color c) { if (c != Green) bad |= 4; }
    try { throw_double(); bad |= 8; } catch (double d) { if (d != 1.5) bad |= 8; }
    try { throw_pointer(); bad |= 16; } catch (int *p) { if (*p != 9) bad |= 16; }
    try { throw_pointer(); bad |= 32; } catch (void *p) { if (*(int *)p != 9) bad |= 32; }
    try { throw_dog(); bad |= 64; } catch (Animal &a) { if (a.legs != 4) bad |= 64; }
    try { throw_dog(); bad |= 128; } catch (Dog d) { if (d.tail != 3) bad |= 128; }
    printf("%s %d\n", bad ? "FAIL" : "ok", bad);
    return bad;
}
