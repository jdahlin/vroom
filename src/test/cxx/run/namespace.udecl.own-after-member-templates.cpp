/* [namespace.udecl]/14: a member function declared after a using-declaration
   of a base's member function templates of its name: both are candidates
   (V8's Factory::New beside using FactoryBase<Factory>::New) */
extern "C" int printf(const char *, ...);

template <class Impl> struct FactoryBase {
    template <class T> T New(T v) { return v + 1; }
    template <class T, int K> T New() { return K; }
};

struct Factory : FactoryBase<Factory> {
    using FactoryBase<Factory>::New;
    int New(const char *s, int n) { return s[0] + n; }
    int both() { return New(1) * 100 + New("a", 2); }
};

int main()
{
    Factory f;
    printf("%d %d %d %d\n", f.New(4), f.New<long, 7>() == 7, f.New("b", 1),
           f.both());
    return 0;
}
