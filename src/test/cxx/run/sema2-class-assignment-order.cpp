/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.copy.assign]: the right operand binds to the copy assignment's
   reference parameter, and its bytes are read by the copy, after the left
   operand is evaluated (here the left changes the right object). */
struct S { int x; int y; };
S a, b;
S *dest()
{
    a.x = 2;
    return &b;
}
int main()
{
    a.x = 1;
    a.y = 3;
    *dest() = a;
    return (b.x != 2) + 2 * (b.y != 3);
}
