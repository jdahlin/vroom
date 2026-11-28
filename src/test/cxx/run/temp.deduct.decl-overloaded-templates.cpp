/* [temp.deduct.decl]: which of overloaded function templates an explicit
   specialization or instantiation refers to: deduction from the declared
   function type, the associated constraints, then partial ordering
   ([temp.func.order], [temp.deduct.partial]/3.3: the whole function type) */
extern "C" int printf(const char *, ...);

template <class T> constexpr bool is_pointer = false;
template <class T> constexpr bool is_pointer<T *> = true;
template <class T> constexpr bool is_enum = __is_enum(T);

/* constraints leave one (V8's PrintCheckOperand) */
template <class T>
    requires(!is_pointer<T> && !is_enum<T>)
int print(T) { return 1; }
template <class T>
    requires(is_pointer<T>)
int print(T) { return 2; }
template <class T>
    requires(is_enum<T>)
int print(T) { return 3; }
template <class T>
    requires(sizeof(T) == 1000)
int print(const T &) { return 4; }

template <> int print<char>(char) { return 10; }
template <> int print<char *>(char *) { return 20; }
template <> int print<const char *>(const char *) { return 30; }

/* partial ordering leaves one: the more specialized */
template <class T> int order(T) { return 1; }
template <class T> int order(T *) { return 2; }
template <class T> int order(const T *) { return 3; }
template <> int order(int) { return 100; }
template <> int order(int *) { return 200; }
template <> int order<int>(const int *) { return 300; }

/* the more constrained of two equivalent templates */
template <class T> int constrained(T) { return 1; }
template <class T>
    requires(sizeof(T) == 1)
int constrained(T) { return 2; }
template <> int constrained<char>(char) { return 40; }
template <> int constrained<int>(int) { return 50; }

/* explicit instantiation definitions name one too */
template <class T> int instantiated(T) { return 5; }
template <class T> int instantiated(T *) { return 6; }
template int instantiated(long *);
template int instantiated<long>(long);

int main()
{
    char c = 'a';
    int i = 0;
    long l = 0;
    char *p = &c;
    const char *q = p;
    const int *ci = &i;
    int r = 0;
    if (print(c) != 10 || print(p) != 20 || print(q) != 30 || print(i) != 1 ||
        print(&i) != 2)
        r = 1;
    if (order(i) != 100 || order(&i) != 200 || order(ci) != 300 ||
        order(l) != 1 || order(&l) != 2)
        r = 2;
    if (constrained(c) != 40 || constrained(i) != 50 || constrained(l) != 1)
        r = 3;
    if (instantiated(l) != 5 || instantiated(&l) != 6)
        r = 4;
    printf("%d\n", r);
    return r;
}
