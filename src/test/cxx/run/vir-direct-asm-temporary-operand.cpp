// [class.temporary]/4: a class temporary that is an asm operand is destroyed
// at the end of the asm statement.
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

int destroyed;

struct T {
    int value = 3;
    ~T()
    {
        destroyed++;
    }
};

__attribute__((noinline)) void use()
{
    asm volatile("" ::"r"(T{}));
}

int main()
{
    use();
    printf("%d\n", destroyed);
    return destroyed != 1;
}
