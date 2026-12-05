// A member of a trivially copyable class initialized by a constructor call
// in its default member initializer is that object: the implicit default
// constructor calls the member's constructor on the member, never on a
// temporary copied in ([class.base.init]/9.1).  LLVM's
// CommandLineCommonOptions, made by ManagedStatic's new C(): each
// OptionCategory registers `this` in its constructor.
static const void *registered[4];
static int count;
struct category {
    int id;
    category(int v) : id(v) { registered[count++] = this; }
};
struct option {
    category *c;
    option(category *k) : c(k) {}
};
struct common {
    int a{1};
    category generic{7};
    option help{&generic};
    category general{8};
};
template <class C> struct creator {
    static C *call() { return new C(); }
};
int main() {
    common *p = creator<common>::call();
    if (count != 2 || registered[0] != &p->generic ||
        registered[1] != &p->general)
        return 1;
    if (p->help.c != &p->generic || p->generic.id != 7 || p->a != 1)
        return 2;
    common local;
    if (registered[2] != &local.generic || registered[3] != &local.general)
        return 3;
    return 0;
}
