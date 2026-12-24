/* `c ? a : b` of two objects: their fields in registers and one branch.
 *
 * Why: the address chosen was kept, so both objects were stored, and the copy was one load of 16
 * bytes behind two stores of 8, which waits for both.  Each select then had a branch of its own and
 * three moves through a scratch register.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: rectangle: \(%rsp
 * NO-OPERAND: rectangle: %xmm14
 * MATCH: rectangle: ^[^j]*jg[^j]*$
 * NO-MATCH: store_one: \(%rsp
 * MATCH: store_one: ^[^j]*jg[^j]*$
 * NO-MATCH: vector: \(%rsp
 * NO-OPERAND: vector: %xmm14
 * NO-MATCH: assign: \(%rsp
 * WITHOUT: both_read: setg
 */
struct Rectangle {
    float left, top, right, bottom;
};
typedef float V __attribute__((vector_size(16)));
extern "C" {
Rectangle rectangle(int n, Rectangle a, Rectangle b) { return n > 3 ? a : b; }
void store_one(Rectangle *to, int n, Rectangle a, Rectangle b) { *to = n > 3 ? a : b; }
V vector(int n, V x, V y) { return n > 3 ? x : y; }
void assign(Rectangle *to, bool c, const Rectangle &a, Rectangle b)
{
    Rectangle t = a;
    *to = c ? t : b;
}
double both_read(int n, double a, double b, double c, double d)
{
    return (n > 3 ? a : b) - (n > 3 ? c : d);
}
}
