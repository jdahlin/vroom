#include <stdio.h>
struct Point { int x; double y; };
enum Color { Red, Green };
void throw_int(); void throw_point(); void throw_color(); void throw_double();
int main()
{
    int bad = 0;
    try { throw_int(); bad |= 1; } catch (int v) { if (v != 42) bad |= 1; }
    try { throw_point(); bad |= 2; } catch (Point p) { if (p.x != 7 || p.y != 2.5) bad |= 2; }
    try { throw_color(); bad |= 4; } catch (Color c) { if (c != Green) bad |= 4; }
    try { throw_double(); bad |= 8; } catch (double d) { if (d != 1.5) bad |= 8; }
    printf("%s\n", bad ? "FAIL" : "ok");
    return bad;
}
