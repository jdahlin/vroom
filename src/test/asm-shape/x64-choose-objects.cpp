/* `c ? a : b` of two objects: their fields in registers and one branch.
 *
 * Why: the address chosen was kept, so both objects were stored, and the copy was one load of 16
 * bytes behind two stores of 8, which waits for both.  Each select then had a branch of its own and
 * three moves through a scratch register.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * WITHOUT: rectangle (%rsp)
 * WITHOUT: rectangle %xmm14
 * MATCH: rectangle: ^[^j]*jg[^j]*$
 * WITHOUT: store_one (%rsp)
 * MATCH: store_one: ^[^j]*jg[^j]*$
 * WITHOUT: vector (%rsp)
 * WITHOUT: vector %xmm14
 * WITHOUT: assign (%rsp)
 * WITHOUT: both_read setg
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
