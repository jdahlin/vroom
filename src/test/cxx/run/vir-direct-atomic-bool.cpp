/* cxx-run-vflags: -fvir-cxx=only */
/* An integer operand of an _Atomic(bool) operation is converted by
   [conv.bool], not cut to its low byte. */
extern "C" int printf(const char *, ...);

_Atomic(bool) flag;

__attribute__((noinline)) void operations(int n)
{
    __c11_atomic_init(&flag, n);
    printf("%d\n", static_cast<int>(__c11_atomic_load(&flag, 5)));
    __c11_atomic_store(&flag, false, 5);
    __c11_atomic_store(&flag, n, 5);
    printf("%d\n", static_cast<int>(__c11_atomic_load(&flag, 5)));
    __c11_atomic_store(&flag, false, 5);
    printf("%d\n", static_cast<int>(__c11_atomic_exchange(&flag, n, 5)));
    printf("%d\n", static_cast<int>(__c11_atomic_load(&flag, 5)));
}

int main(int argc, char **) { operations(256 * argc); }
