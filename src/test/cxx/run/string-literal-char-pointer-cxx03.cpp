/* C++03 4.2/2 ([diff.lex]/3): a string literal converts to char * (deprecated),
   Exact Match; CWG 83: a function that needs it is worse than one that
   does not */
/* cxx-run-flags: -std=c++98 -Wno-deprecated-writable-strings -Wno-writable-strings */
static int f(const char *) { return 1; }
static int f(char *) { return 2; }
static int length(char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

int main()
{
    if (f("foo") != 1)
        return 1;
    if (length("four") != 4)
        return 2;
    return 0;
}
