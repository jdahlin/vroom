// [expr.comma]/1: a comparison with a constexpr object's member is not
// replaced by its value when the other operand does something.
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

struct S {
    int v;
};
constexpr S object{1};
int global;

__attribute__((noinline)) int count()
{
    if (object.v == (++global, 1))
        return global;
    return -1;
}

int main()
{
    int made = count();
    printf("%d %d\n", made, global);
    return made != 1 || global != 1;
}
