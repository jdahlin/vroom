// [class.friend]/11, [temp.friend]: a member class of a class template names
// friend a class declared after it, and that class's base-clause is what
// instantiates the template (V8's ExternalPointerTable::Space).
extern "C" int printf(const char *, ...);

namespace n
{
template <class E> struct base {
    struct space {
        int b = 1;
    };
};
template <class E, int S> struct table : base<E> {
    struct space : public base<E>::space {
        int get() { return secret; }

      private:
        friend class table<E, S>;
        friend class pointer;
        int secret = 3;
    };
};
class pointer : public table<int, 1>
{
  public:
    static int peek()
    {
        table<int, 1>::space s;
        return s.secret + s.b;
    }
};
} // namespace n

int main()
{
    n::table<int, 1>::space s;
    printf("%d %d\n", n::pointer::peek(), s.get());
}
