// [basic.scope.pdecl]/7.2, [dcl.type.elab]/4: `class IO &` in a class
// template's member declares IO in the enclosing namespace when the template
// is defined, though the analysis analyses the member only when the template
// is instantiated: a later template's plain IO finds that declaration, not
// IO's definition after it (LLVM's YAMLTraits.h, has_SequenceMethodTraits
// then has_CustomMappingTraits).

namespace yaml {
template <class T> struct has_size {
    using Signature = long (*)(class IO &, T &);
    static constexpr int value = sizeof(Signature);
};
template <class T> struct has_input {
    using Signature = void (*)(IO &io, T &v);
    template <class U> static int call(Signature f, U &v);
};
class IO {
  public:
    int seen = 0;
};
template <class T>
template <class U>
int has_input<T>::call(Signature f, U &v)
{
    IO io;
    f(io, v);
    return io.seen;
}
void read(IO &io, int &v) { io.seen = v + 1; }
} // namespace yaml

int main()
{
    int v = 41;
    if (yaml::has_size<int>::value != sizeof(void (*)()))
        return 1;
    if (yaml::has_input<int>::call(yaml::read, v) != 42)
        return 2;
    return 0;
}
