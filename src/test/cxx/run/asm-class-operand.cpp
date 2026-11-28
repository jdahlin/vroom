/* [ext:gnu_asm] a small class as an "r" or "m" operand (Highway's
   PreventElision of a hwy::float16_t) */
struct half {
    unsigned short bits;
};
template <class T> void prevent_elision(T &&output)
{
    asm volatile("" : "+r"(output) : : "memory");
}
int main()
{
    half a = {5};
    prevent_elision(a);
    half b = {7};
    asm volatile("" : "+m"(b));
    return a.bits + b.bits == 12 ? 0 : 1;
}
