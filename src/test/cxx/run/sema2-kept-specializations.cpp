/* cxx-run-flags: -fsema2 */
/* [temp.expl.spec]/3 (CWG727): explicit specializations a class template
   keeps of its member templates, chosen for each of its specializations */
extern "C" int printf(const char *, ...);

template <class T> struct Kept {
    template <class U> struct Inner {
        static int which() { return 0; }
    };
    template <> struct Inner<int> {
        static int which() { return 1; }
    };
    template <> struct Inner<T *> {
        static int which() { return 2 + sizeof(T); }
    };
    template <class U> struct Inner<U **> {
        static int which() { return 100; }
    };

    template <class U> static constexpr int value = 0;
    template <> constexpr int value<int> = 1;
    template <> constexpr int value<T *> = 2 + sizeof(T);

    template <class U> static int call() { return 0; }
    template <> int call<int>() { return 1; }
    template <> int call<T *>() { return 2 + sizeof(T); }

    template <class U> static int stored;
    template <> inline int stored<int> = 7;
};
template <class T> template <class U> int Kept<T>::stored = 5;

/* a member template specialized in the class of its template */
struct Outer {
    template <class> struct E {
        template <class> struct F {
            int read() { return 0; }
        };
    };
    template <> template <class T> struct E<char>::F {
        int read() { return sizeof(T); }
    };
};

/* a partial specialization of a class's member template, declared by a
   qualified name before its definition */
struct Named {
    template <class T> struct Of {
        static constexpr int n = 0;
    };
};
template <class T> struct Named::Of<T *>;
template <class T> struct Named::Of<T *> {
    static constexpr int n = 1;
};

int main()
{
    typedef Kept<char> K;
    typedef Kept<long long> L;
    printf("%d %d %d %d %d\n", K::Inner<int>::which(),
           K::Inner<char *>::which(), K::Inner<long long *>::which(),
           L::Inner<long long *>::which(), K::Inner<char **>::which());
    printf("%d %d %d %d\n", K::value<int>, K::value<char *>,
           K::value<long long *>, L::value<long long *>);
    printf("%d %d %d %d\n", K::call<int>(), K::call<char *>(),
           K::call<long long *>(), L::call<long long *>());
    printf("%d %d\n", K::stored<char>, K::stored<int>);
    Outer::E<char>::F<short> f;
    Outer::E<int>::F<short> g;
    printf("%d %d\n", f.read(), g.read());
    printf("%d %d\n", Named::Of<int>::n, Named::Of<int *>::n);
    return 0;
}
