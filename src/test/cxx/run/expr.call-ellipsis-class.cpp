/* [expr.call]/12: an argument of class type passed for an ellipsis is
   conditionally-supported; a trivially copyable class is passed by value
   (libc++abi's DumpVisitor::wantsNewline(...) takes NodeArray this way). */
struct Pair {
    long a;
    long b;
};

struct Small {
    char c;
};

static int sink(...) { return 7; }
static int sink(const int *) { return 1; }

template <typename T> static int via(T t) { return sink(t); }

int main()
{
    Pair p = {2, 3};
    Small s = {4};
    if (sink(p, s, 5) != 7)
        return 1;
    if (via(p) != 7 || via(s) != 7)
        return 2;
    int x = 0;
    if (via(&x) != 1)
        return 3;
    return 0;
}
