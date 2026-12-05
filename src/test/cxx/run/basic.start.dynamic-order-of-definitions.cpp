// Variables with ordered initialization are initialized in the order of
// their definitions ([basic.start.dynamic]/3.1), not of their first
// declarations: LLVM's llvm-pdbutil.h declares the options extern, and
// their definitions register in a cl::SubCommand defined before them.
static int order;
struct group {
    int made;
    group() : made(++order) {}
};
struct opt {
    int made;
    int group_made;
    opt(group &g) : made(++order), group_made(g.made) {}
};
namespace opts {
extern opt declared;
}
namespace opts {
group dump;
opt declared(dump);
opt plain(dump);
}
int main()
{
    if (opts::dump.made != 1)
        return 1;
    if (opts::declared.made != 2 || opts::declared.group_made != 1)
        return 2;
    return opts::plain.made == 3 ? 0 : 3;
}
