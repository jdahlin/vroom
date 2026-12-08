// AAPCS64: a zero-width bit-field ends a volatile one's memory location, so
// each access is of one byte (bench/vcc-vir-x86.py).
struct Split {
    volatile unsigned a : 1;
    unsigned char : 0;
    volatile unsigned b : 1;
};
void set_first(Split *s)
{
    s->a = 1;
}
