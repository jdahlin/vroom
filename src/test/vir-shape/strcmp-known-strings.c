// strcmp of two local arrays that only ever receive copies of one string literal each is a
// constant, as clang's: the call is gone (and the copies are dead stores).  An array that something
// else writes, or whose address leaves the function, is not known.
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: redundant-extensions
// CHECK-NOT: ordered: call @strcmp
// CHECK: escapes: call @strcmp
// CHECK: written: call @strcmp
extern int strcmp(const char *, const char *);
extern char *strcpy(char *, const char *);
extern void take(char *);

int ordered(void)
{
    char a[8], b[8];
    strcpy(a, "abc");
    strcpy(b, "abd");
    return strcmp(a, b) < 0;
}

int escapes(void)
{
    char a[8], b[8];
    strcpy(a, "abc");
    strcpy(b, "abd");
    take(a);
    return strcmp(a, b) < 0;
}

int written(int i)
{
    char a[8], b[8];
    strcpy(a, "abc");
    strcpy(b, "abd");
    a[i & 3] = 'z';
    return strcmp(a, b) < 0;
}
