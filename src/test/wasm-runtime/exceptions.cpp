// throw and catch across frames with a destructor between, catch (...), a rethrow; exit() in a frame with a
// live object, whose destructor must not run
extern "C" int printf(const char *, ...);
extern "C" void exit(int);

struct Noisy {
    const char *name;
    ~Noisy() { printf("~%s\n", name); }
};

__attribute__((noinline)) static void thrower(int v)
{
    Noisy n{"thrower"};
    if (v)
        throw v;
}

__attribute__((noinline)) static int middle(int v)
{
    try {
        thrower(v);
    } catch (long) {
        return -1;
    } catch (...) {
        printf("rethrow\n");
        throw;
    }
    return 0;
}

int main()
{
    int total = 0;
    for (int i = 0; i < 3; i++) {
        try {
            total += middle(i);
        } catch (int v) {
            printf("caught %d\n", v);
            total += v * 10;
        }
    }
    Noisy alive{"main"};
    printf("total %d\n", total);
    exit(9);
}
