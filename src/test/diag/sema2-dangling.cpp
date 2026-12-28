/* diag-vxx-flags: -std=c++23 */
// [impl.clang] -Wdangling and -Wreturn-stack-address: what a call returns
// refers to its [[clang::lifetimebound]] arguments and object.
struct Text {
    Text();
    ~Text();
    const char *data() const [[clang::lifetimebound]];
    const Text &self() const [[clang::lifetimebound]];
    Text &operator=(const Text &);
};
Text make();
const int &least(const int &a [[clang::lifetimebound]],
                 const int &b [[clang::lifetimebound]]);
const int *address(const int &a [[clang::lifetimebound]]);
const int &unrelated(const int &a);
template <class T> const T &same(const T &t [[clang::lifetimebound]])
{
    return t;
}
struct View {
    View(const Text &of [[clang::lifetimebound]]);
};

void variables(int i)
{
    const int &extended = 1;
    const int &a = least(i, 2);
    const int &b = least(i, i);
    const int &c = unrelated(3);
    const int *d = address(4);
    const Text &e = make().self();
    const char *f = make().data();
    const int &g = same(5);
    View h = make();
    const int &j = i ? least(6, i) : i;
}

const int &returned_local()
{
    int local = 1;
    return least(local, local);
}
const int *returned_address(int parameter)
{
    return &parameter;
}
int *returned_array()
{
    int elements[3];
    return elements + 1;
}
int &returned_through_reference()
{
    int local = 0;
    int &reference = local;
    return reference;
}
const int &returned_temporary()
{
    return 1;
}
int &returned_static()
{
    static int kept;
    return kept;
}
