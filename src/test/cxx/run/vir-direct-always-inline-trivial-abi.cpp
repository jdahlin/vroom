/* cxx-run-requires: os!=windows */
/* (trivial_abi for Microsoft's ABI is refused) */
// [expr.call]/7 a trivial_abi class parameter of an always_inline function
// is destroyed by the callee, when its body is left
//% flags -fvir-cxx=only
static int destroyed, order[4];

struct [[clang::trivial_abi]] Owner {
    int id;
    explicit Owner(int i) : id(i) {}
    Owner(const Owner &o) : id(o.id) {}
    ~Owner() { order[destroyed++] = id; }
};
struct Local {
    ~Local() { order[destroyed++] = 9; }
};

__attribute__((always_inline)) inline int take(Owner o, int n)
{
    Local l;
    if (n > 5)
        return o.id + 100;
    return o.id;
}

int main()
{
    int a = take(Owner(1), 1);
    int b = take(Owner(2), 7);
    return a != 1 || b != 102 || destroyed != 4 || order[0] != 9 ||
           order[1] != 1 || order[2] != 9 || order[3] != 2;
}
