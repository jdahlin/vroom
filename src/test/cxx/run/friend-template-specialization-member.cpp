/* [class.access]/6: a member of an explicit specialization of a friend class
   template names the granting class's private members, in its declarator-id
   too (breakpad's SimpleSerializer<BasicSourceLineResolver::Inline>) */
class Resolver {
    struct Inline { int a; };
    template <class> friend class Serializer;
public:
    static int run();
};
template <class T> class Serializer;
template <> class Serializer<Resolver::Inline> {
    typedef Resolver::Inline Inline;
public:
    Serializer();
    static int size(const Inline &in);
    int bias;
};
Serializer<Resolver::Inline>::Serializer() : bias(1) {}
int Serializer<Resolver::Inline>::size(const Inline &in) { return in.a; }
int Resolver::run()
{
    Inline in = {41};
    Serializer<Inline> s;
    return Serializer<Inline>::size(in) + s.bias;
}
int main() { return Resolver::run() != 42; }
