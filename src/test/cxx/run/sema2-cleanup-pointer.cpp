/* cxx-run-flags: -fsema2 */
/* [ext:gnu_attributes]: cleanup written in a ptr-operator is the variable's */
extern "C" int printf(const char *, ...);

static void done(int **p) { printf("cleanup %d\n", **p); }

int main()
{
    int value = 3;
    {
        int *__attribute__((unused, cleanup(done))) held = &value;
        value = 7;
        printf("body\n");
    }
    printf("after\n");
    return 0;
}
