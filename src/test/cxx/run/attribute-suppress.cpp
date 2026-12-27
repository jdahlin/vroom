// [dcl.attr.grammar]/6: clang::suppress (also gsl::suppress) silences clang's static
// analyzer and changes nothing: before a statement, a declaration statement and a declaration
// (WebKit's BCRASH and RELEASE_BASSERT).
[[clang::suppress]] static int twice(int v) { return v + v; }
struct [[clang::suppress]] pair {
    [[clang::suppress]] int first;
};

int main()
{
    int n = 0;
    int *p = &n;
    [[clang::suppress]] *p = 1;
    [[clang::suppress("core.NullDereference")]] *p += 1;
    [[gsl::suppress("lifetime")]] *p += 1;
    [[clang::suppress]] int q = twice(*p);
    [[clang::suppress]] { q++; }
    do {
        [[clang::suppress]] q++;
    } while (0);
    pair one{q};
    return one.first != 8;
}
