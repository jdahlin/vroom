/* diag-vxx-flags: -std=c++20 -fsema2 -fms-compatibility */
/* [temp.dep]/3, [impl.clang]: with -fms-compatibility an undeclared name in
   a class template with dependent bases is looked up in them, with a warning */
void taken(int, int);

template <typename T> struct Base {
    typedef T Known;
    T variable;
    void taken(T);
    void of_object();
    static void of_class();
};

template <typename T> struct Derived : Base<T> {
    Known member;
    T copy = variable;
    void calls(T a)
    {
        taken(a);
        taken(1);
    }
    static void no_object()
    {
        of_class();
        of_object();
    }
    void missing()
    {
        absent = 1;
        Absent::call();
        Absent *pointer = new Absent;
        ::size_t size = sizeof(size_t);
    }
    struct Inner {
        int inner()
        {
            return variable; /* Inner has no dependent base */
        }
    };
};
template <typename T> struct Outside : Base<T> {
    Unknown unknown; /* outside a function only a known type is found */
};
template struct Derived<int>;
