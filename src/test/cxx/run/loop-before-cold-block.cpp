/* cxx-run-flags: -fexceptions */
/* A loop at the end of the code that runs often, whose exit is a block that throws: the function's
   return stands between the two, and the way out of the loop must still reach the throw. */
static int written;

[[gnu::noinline]] static void note(int n)
{
    written = written * 10 + n;
}

/* (a call first: the frame is made at the entry) an earlier return, a loop with its test at the end, then the throw */
[[gnu::noinline]] static int checked(int k, const char *text)
{
    note(0);
    if (k)
        return k + 1;
    do {
        note(*text - '0');
        text++;
    } while (*text);
    throw written;
}

/* the same with the test in front, and a value of the loop thrown */
[[gnu::noinline]] static int counted(int k, int n)
{
    note(0);
    if (k)
        return k + 2;
    int sum = 0;
    for (int i = 0; i < n; i++) {
        note(i);
        sum += i;
    }
    throw sum;
}

int main()
{
    int caught = 0;

    try {
        checked(0, "123");
        return 1;
    } catch (int n) {
        caught = n;
    }
    if (caught != 123 || checked(4, "") != 5)
        return 2;
    try {
        counted(0, 5);
        return 3;
    } catch (int n) {
        caught = n;
    }
    if (caught != 10 || counted(4, 0) != 6)
        return 4;
    try {
        counted(0, 0);
        return 5;
    } catch (int n) {
        caught = n;
    }
    return caught;
}
