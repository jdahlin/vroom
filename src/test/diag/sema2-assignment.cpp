/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [expr.ass], as clang diagnoses it: what is not a modifiable
   lvalue, a right operand of no conversion, invalid compound operands,
   warnings of the right operand, assignments in constant expressions */
const int c = 1;
int arr[3];
int *p;
double d;
double *q;
char ch;
const int *cp;
void *v;
bool b;
void fine(int x)
{
    x = 2;
    x = x;
    p = &x;
    p = 0;
    p = nullptr;
    b = p;
    v = p;
    (ch) = 2;
    ch += 300;
    (x = 1) = 2;
}
void to_const() { c = 3; }
void to_const_reference(const int &r) { r = 4; }
void to_prvalue(int x) { 3 = x; }
void to_array() { arr = arr; }
void pointer_compound() { p *= 2; }
void integer_to_pointer() { p = 1; }
void pointer_to_integer(int x) { x = p; }
void pointer_to_char() { ch = p; }
void pointer_to_double() { d = p; }
void pointer_types() { p = q; }
void address_types() { p = &d; }
void discards_qualifiers() { p = cp; }
void from_void_pointer() { p = v; }
void remainder_double(int x) { x %= 2.0; }
void shift_double(int x) { x <<= d; }
void narrowing() { ch = 300; }
void literal() { ch = 1.5; }
void faults(int x)
{
    x = 1 / 0;
    x += 1 << 40;
}
constexpr int k = (ch = 1);
static_assert((ch += 2) == 3);
volatile int vol;
void volatiles(int x)
{
    vol = 1;
    vol += 2;
    (vol = 4);
    x = (vol += 1);
    x = vol = 3;
}
