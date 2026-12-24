/* cxx-run-flags: -fsema2 */
/* constraints compared across a class template's arguments and depths */
extern "C" int printf(const char *, ...);

template <class T, class U> concept With = sizeof(T) >= sizeof(U);

template <typename Outer> struct Holder {
    template <With<Outer> T> static int which() { return 0; }
    template <class T> static int sized() requires(sizeof(Outer) == 4);
};
template <> template <With<int> T> int Holder<int>::which() { return 1; }
template <> template <With<char> T> int Holder<char>::which() { return 2; }

/* a specialized member template's symbol has its own head's constraints */
template <class A> struct Heads {
    template <class T> requires With<T, A> static int head() { return 0; }
    template <class T> static int trailing() requires With<T, A> { return 0; }
};
template <> template <class T> requires With<T, int>
int Heads<int>::head() { return 3; }
template <> template <class T>
int Heads<int>::trailing() requires With<T, int> { return 4; }

template <int N> struct Bound {
    template <class T>
    static constexpr int pick() requires(sizeof(int[N * 1073741824 + 4]) == 16)
    {
        return 1;
    }
    template <class T> static constexpr int pick() requires(sizeof(int[N]) == 16)
    {
        return 2;
    }
};

template <class T> concept Any = true;
template <class T> struct Self {
    template <class F> requires Any<Self<T>> int call(F f);
};
template <class U> template <class G> requires Any<Self<U>>
int Self<U>::call(G g) { return g + 1; }

/* a friend template declared in a class template, then by the namespace */
template <class = void> class Befriends {
    template <class... Ts> requires(sizeof...(Ts) > 0) friend class Peer;
    static constexpr int secret = 40;
};
template <class... Ts> requires(sizeof...(Ts) > 0) class Peer {
  public:
    static int read() { return Befriends<>::secret + sizeof...(Ts); }
};

/* a local class names a reference bound to a constant address */
int global = 7;
int local()
{
    int &alias = global;
    struct Reader {
        int read() { return alias; }
        int *where() { return &alias; }
    };
    Reader r;
    *r.where() += 1;
    return r.read();
}

/* a type formed before the exception specification is known */
class Early {
    void f() noexcept(noexcept(1));
    decltype(&Early::f) pointer;
};

int main()
{
    printf("%d %d %d\n", Holder<int>::which<int>(), Holder<char>::which<int>(),
           Holder<short>::which<int>());
    printf("%d %d\n", Heads<int>::head<long>(), Heads<int>::trailing<int>());
    printf("%d\n", Bound<4>::pick<int>());
    printf("%d\n", Self<int>().call(4));
    printf("%d\n", Peer<int, char>::read());
    printf("%d %d\n", local(), global);
    printf("%d\n", !nullptr);
    return 0;
}
