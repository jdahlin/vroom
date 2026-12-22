/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* sema2: [ext:gnu_asm] asm statements: operands in registers, in memory and
   constant, matching and fixed ones, flag outputs, asm goto, in a template;
   [dcl.asm] at namespace scope */
extern "C" int putchar(int);
void put(const char *s) { for (; *s; s++) putchar(*s); }
void num(long n) { if (n < 0) { putchar('-'); n = -n; } if (n > 9) num(n / 10); putchar('0' + n % 10); }
int p(const char *s, long n) { put(s); num(n); put(" "); return 0; }
int nl() { put("\n"); return 0; }
asm(".globl sema2_file_asm\n.type sema2_file_asm,@function\nsema2_file_asm: movl $77, %eax\n ret\n");
extern "C" int sema2_file_asm();

static int add(int a, int b)
{
    int sum;
    asm("movl %1, %0; addl %2, %0" : "=&r"(sum) : "r"(a), "rm"(b) : "cc");
    return sum;
}
static int named(int a)
{
    asm volatile("shll %[count], %[value]" : [value] "+r"(a) : [count] "I"(3));
    return a;
}
static long in_memory(long v)
{
    long out;
    asm("movq %1, %%rcx; incq %%rcx; movq %%rcx, %0" : "=m"(out) : "m"(v)
        : "rcx", "memory");
    return out;
}
static unsigned low, high;
static void fixed(unsigned a, unsigned b)
{
    asm("mull %3" : "=a"(low), "=d"(high) : "0"(a), "r"(b) : "cc");
}
static bool is_zero(int v)
{
    bool z;
    asm("testl %1, %1" : "=@ccz"(z) : "r"(v));
    return z;
}
static double doubled(double v)
{
    asm("addsd %0, %0" : "+x"(v));
    return v;
}
struct Small { short a, b; };
static Small swapped(Small s)
{
    asm("roll $16, %0" : "+r"(s));
    return s;
}
struct Log {
    int id;
    ~Log() { p("~", id); }
};
static int branch(int v)
{
    Log outer{1};
    {
        asm goto("testl %0, %0; js %l[negative]; jz %l2" : : "r"(v)
                 : "cc" : negative, zero);
        return 1;
    }
zero:
    return 0;
negative:
    return -1;
}
static int goto_output(int v)
{
    int out;
    asm goto("leal 5(%1), %0; testl %1, %1; jz %l2" : "=&r"(out) : "r"(v)
             : "cc" : zero);
    return out;
zero:
    return -out;
}
template <typename T, int N> T in_template(T v)
{
    asm("add %1, %0" : "+r"(v) : "i"(N) : "cc");
    asm goto("jmp %l0" : : : : done);
    return 0;
done:
    return v;
}
static int in_expression(int v)
{
    return ({ int r; asm("negl %0" : "=r"(r) : "0"(v) : "cc"); r; }) + 1;
}
struct Bits { int a : 3, b : 7; };
static int bit_field(Bits x)
{
    asm("addl %k1, %k0" : "+r"(x.b) : "r"(x.a) : "cc");
    asm goto("movl $2, %0; jmp %l1" : "=r"(x.a) : : : out);
out:
    return x.a * 100 + x.b;
}
int main()
{
    Bits bits{1, 20};
    p("bits", bit_field(bits));
    asm("nop");
    p("file", sema2_file_asm());
    p("add", add(3, 4));
    p("named", named(5));
    p("memory", (int)in_memory(41));
    fixed(0x80000000u, 6);
    p("low", (int)low);
    p("high", (int)high);
    p("zero", is_zero(0));
    p("nonzero", is_zero(9));
    p("doubled", (int)doubled(2.25));
    Small s{1, 2};
    s = swapped(s);
    p("a", s.a);
    p("b", s.b);
    nl();
    p("neg", branch(-5));
    p("0", branch(0));
    p("pos", branch(5));
    p("out", goto_output(3));
    p("out0", goto_output(0));
    p("t", in_template<int, 7>(1));
    p("tl", (int)in_template<long, 9>(1));
    p("e", in_expression(4));
    nl();
}
