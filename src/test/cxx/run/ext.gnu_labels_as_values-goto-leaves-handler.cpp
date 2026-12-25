//% flags -fexceptions -fsema2
/* [ext:gnu_labels_as_values]: goto *&&label is goto label ([impl.clang]): it leaves a handler as that does, destroying the exception object ([except.throw]/4) and the handler's variables */
int alive, destroyed;
struct Counted {
    Counted() { alive++; }
    Counted(const Counted &) { alive++; }
    ~Counted() { alive--; destroyed++; }
};
int leaves(bool thrown)
{
    try {
        if (thrown)
            throw Counted();
    } catch (const Counted &) {
        Counted local;
        goto *&&out;
    }
    return 1;
out:
    return 2;
}
int main()
{
    if (leaves(false) != 1 || leaves(true) != 2)
        return 1;
    return alive != 0 || destroyed != 2;
}
