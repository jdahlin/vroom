// [class.access]/4, [class.access.base]/5, [expr.new]/24, [expr.delete]/12,
// [class.temporary]/4: access applies to every use of a member's name, the
// allocation functions and the destructor of a temporary included; a public
// member of a private base is not accessible through the derived class
typedef decltype(sizeof 0) Size;

struct Base {
    void set();
    void set(int);
    static int count;
    typedef int Number;
    enum Kind { First };
    template <class T> struct Inner {
    };
    int value;
};
struct Hidden : private Base {
};
struct Shown : private Base {
    using Base::count;
    using Base::First;
    using Base::Number;
    using Base::set;
};
template <class T>
concept calls = requires(T t) { t.set(1); };
template <class T>
concept counts = requires { T::count; };
template <class T>
concept numbers = requires { typename T::Number; };
template <class T>
concept enumerates = requires { T::First; };
template <class T>
concept nests = requires { typename T::template Inner<int>; };
template <class T>
concept points = requires { &T::value; };
static_assert(calls<Base> && calls<Shown> && !calls<Hidden>);
static_assert(counts<Base> && counts<Shown> && !counts<Hidden>);
static_assert(numbers<Base> && numbers<Shown> && !numbers<Hidden>);
static_assert(enumerates<Base> && enumerates<Shown> && !enumerates<Hidden>);
static_assert(nests<Base> && !nests<Hidden>);
static_assert(points<Base> && !points<Hidden>);

template <class T>
concept allocates = requires { new T; };
template <class T>
concept deletes = requires(T *p) { delete p; };
struct Open {
    void *operator new(Size);
    void operator delete(void *);
};
struct PrivateNew {
  private:
    void *operator new(Size);
};
struct ProtectedNew {
  protected:
    void *operator new(Size);
};
struct PrivateDelete {
  private:
    void operator delete(void *);
};
static_assert(allocates<Open> && deletes<Open>);
static_assert(!allocates<PrivateNew> && !allocates<ProtectedNew>);
static_assert(!deletes<PrivateDelete>);

template <class T> void take(const T &);
template <class T> T make();
template <class T>
concept binds = requires { take<T>(make<T>()); };
struct Plain {
    ~Plain();
};
class PrivateDestructor {
    ~PrivateDestructor();
};
struct DeletedDestructor {
    ~DeletedDestructor() = delete;
};
static_assert(binds<Plain>);
static_assert(!binds<PrivateDestructor> && !binds<DeletedDestructor>);

/* ... each of them usable where it is accessible */
struct Friendly : private Base {
    friend int through(Friendly &);
};
int through(Friendly &f)
{
    f.set(2);
    return Friendly::First + static_cast<int>(sizeof(Friendly::Number));
}
void Base::set(int)
{
}

int main()
{
    Friendly f;
    return through(f) - 4;
}
