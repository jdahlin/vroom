// [dcl.ref]: an asm operand that names a reference reads the object bound,
// not a value of the reference.
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

#ifdef __x86_64__
#define COPY "mov %1, %0"
#else
#define COPY "mov %w0, %w1"
#endif

static int x = 5;
constexpr int &r = x;

__attribute__((noinline)) int get()
{
    int out;
    asm(COPY : "=r"(out) : "r"(r));
    return out;
}

int main()
{
    x = 9;
    int got = get();
    printf("%d\n", got);
    return got != 9;
}
