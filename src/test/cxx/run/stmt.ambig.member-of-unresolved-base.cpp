//% flags -frtti
/* [stmt.ambig]: B::name(x); where the parser cannot look into a base of B,
   which another template computes, is a call or a declaration by what
   analysis finds (Boost.Statechart, Boost.OpenMethod, Boost.Signals2) */
namespace std
{
class type_info
{
  public:
    bool operator==(const type_info &other) const
    {
        return name == other.name;
    }
    virtual ~type_info();

  private:
    const char *name;
};
} // namespace std

template <class T> struct Identity {
    typedef T type;
};
static int calls;
template <class D> struct Members {
    typedef int number;
    template <unsigned> struct argument {
        typedef int type;
    };
    template <class T> static void take(T *p)
    {
        calls += *p;
    }
    struct Handler {
        static void set(int n)
        {
            calls += n;
        }
    };
    typedef Handler handler;
};
template <class D> struct Pick {
    typedef typename Identity<Members<D>>::type type;
};
template <class D> struct State : Pick<D>::type {
};
struct Machine : State<Machine> {
};
typedef State<int> Alias;

int main()
{
    int ten = 10, hundred = 100;
    int *p = &ten;
    Machine::take(p);
    Machine::handler::set(hundred);
    Machine::number seven = 7;
    Machine::number eight(8);
    Machine::number *to = &seven;
    if (calls != 110 || *to + eight != 15)
        return 1;
    if (&typeid(Alias::argument<0>::type) != &typeid(Alias::number))
        return 2;
    return 0;
}
