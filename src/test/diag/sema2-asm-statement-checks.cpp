//% flags --target=x86_64-linux-gnu -w -ferror-limit=0
/* c_asm_statement_checks.c for the C++ front end, and an asm of a template */
struct incomplete;
struct with_const {
    const int c;
    int d;
};
struct three {
    char c[3];
};
struct four {
    int c;
};
struct bits {
    int b : 3;
};

void template_references(int i)
{
    asm("%1" : : "r"(i));
    asm("%[no]" : : [yes] "r"(i));
    asm("%[]" : : "r"(i));
    asm("%[yes" : : [yes] "r"(i));
    asm("% 0" : : "r"(i));
    asm("%0 %w1 %[yes] %% %= %{ %}" : "+r"(i) : [yes] "r"(i));
    asm("%1" : "+r"(i));
    asm("% no operands");
}

void ties(int i, long l, float f, double d, struct three t, struct four s)
{
    asm("" : "=r"(i) : "0"(f));
    asm("" : "=r"(i) : "0"(1), "0"(2));
    asm("%1" : "=r"(l) : "0"(i));
    asm("%0" : "=r"(l) : "0"(i));
    asm("" : "=r"(i) : "0"(s));
    asm("" : "=r"(t) : "0"(i));
    asm("" : "=m"(s) : "0"(i));
}

void lvalues(struct incomplete *p, struct with_const *q, struct bits *b)
{
    asm("" : "=m"(*p));
    asm("" : : "m"(*p));
    asm("" : "=m"(*q));
    asm("" : "=m"(q->d));
    asm("" : "+m"(b->b));
}

void null_characters(int i)
{
    asm("" : "=r\0"(i));
    asm("" : : "r\0"(i));
    asm("" : : : "memory\0");
}

void clobbers(int i)
{
#if defined(__x86_64__)
    register int bound asm("ecx") = i;
    asm("" : : "r"(bound) : "rcx");
    asm("" : : "a"(i) : "al");
    asm("" : : "a"(i) : "rdx");
#else
    register int bound asm("w9") = i;
    asm("" : : "r"(bound) : "w9");
    asm("" : : "r"(bound) : "w10");
#endif
    asm("" : : : "nosuch");
    asm("" : : : "0", "%1", "cc", "memory");
    asm("" : : : "1000");
}

void immediates(int i)
{
#if defined(__x86_64__)
    asm("" : : "I"(31), "K"(-128), "L"(0xffff), "Ir"(300));
    asm("" : : "I"(32));
    asm("" : : "K"(-129));
    asm("" : : "L"(3));
#endif
    asm("" : : "n"(i - i));
}

void labels(void)
{
lab:
    asm goto("" : : : : lab, lab);
    asm goto("" : : [lab] "i"(0) : : lab);
}

int labelled asm("one");
extern int labelled asm("one");
extern int labelled asm("two");
void called(void) asm("three");
void called(void) asm("four");

template <int N> void in_template()
{
    asm("" : : "I"(N));
}
template void in_template<31>();
template void in_template<32>();

template <class T> void tied(T v)
{
    int i;
    asm("" : "=r"(i) : "0"(v));
}
template void tied(int);
template void tied(float);

/* (not analysed yet; it was read as an object named rsp) */
register unsigned long stack asm("rsp");
register int narrow asm("rsp");
register long other asm("r14");
register double vector asm("xmm0");
register long unknown asm("nosuch");
