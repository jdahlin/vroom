// [ext:gnu_labels_as_values] goto *&&label is goto label, as clang: it
// destroys what it leaves ([stmt.jump]/2) and may leave a try block.
/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-flags: -fexceptions */
static int dead;

struct Counted {
    ~Counted()
    {
        ++dead;
    }
};

__attribute__((noinline)) int scoped()
{
    {
        Counted c;
        goto *&&out;
    }
out:
    return dead;
}

__attribute__((noinline)) int tried()
{
    try {
        goto *(&&out);
    } catch (...) {
        return 1;
    }
out:
    return 0;
}

int main()
{
    if (scoped() != 1)
        return 1;
    return tried();
}
