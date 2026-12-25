/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 recovery (doc/PLAN-sema2-recovery.md, SR1): a block goes on after
   a refused statement, and reports every refusal */

/* several statements of one function, and the uses of what they would
   have declared report nothing */
void several()
{
    typedef float A __attribute__((swift_error(2, 2)));
    int kept = 1;
    typedef float B __attribute__((swift_error(2, 2)));
    A a;
    B b;
    kept++;
    typedef float C __attribute__((swift_error(2, 2)));
}

/* nested blocks, and the statement after them */
void nested(bool c)
{
    if (c) {
        typedef float A __attribute__((swift_error(2, 2)));
        typedef float B __attribute__((swift_error(2, 2)));
    } else {
        typedef float C __attribute__((swift_error(2, 2)));
    }
    while (c) {
        typedef float D __attribute__((swift_error(2, 2)));
    }
    typedef float E __attribute__((swift_error(2, 2)));
}

/* a label inside a refused statement: the jumps to it report nothing */
void label(bool c)
{
    if (c)
        goto inside;
    typedef float A __attribute__((swift_error(2, 2)));
    {
        typedef float B __attribute__((swift_error(2, 2)));
    inside:;
    }
}

/* the next declaration is analysed */
void following()
{
    typedef float A __attribute__((swift_error(2, 2)));
}
int wrong = nothing;

#define REFUSED ({ typedef float M __attribute__((swift_error(2, 2))); true; })

/* a refused condition: the substatements all the same, and a refused first
   substatement: the second all the same */
void controls(bool c)
{
    if (REFUSED) {
        typedef float A __attribute__((swift_error(2, 2)));
    } else {
        typedef float B __attribute__((swift_error(2, 2)));
    }
    while (REFUSED) {
        typedef float D __attribute__((swift_error(2, 2)));
    }
    for (; REFUSED;) {
        typedef float E __attribute__((swift_error(2, 2)));
    }
    for (; c; (void)REFUSED) {
        typedef float K __attribute__((swift_error(2, 2)));
    }
    if (c) {
        typedef float F __attribute__((swift_error(2, 2)));
    } else {
        typedef float G __attribute__((swift_error(2, 2)));
    }
}

/* a statement expression's value after a refused statement */
int value()
{
    return ({
        typedef float A __attribute__((swift_error(2, 2)));
        (__extension__({ typedef float B __attribute__((swift_error(2, 2))); 1; }));
    });
}

/* the handlers of a refused try block */
void handlers()
{
    try {
        typedef float A __attribute__((swift_error(2, 2)));
    } catch (...) {
        typedef float B __attribute__((swift_error(2, 2)));
    }
}

/* every handler after a refused one, the increment after a refused
   condition, and the names of an __extension__ declaration */
void later()
{
    try {
    } catch (int) {
        typedef float A __attribute__((swift_error(2, 2)));
    } catch (...) {
        typedef float B __attribute__((swift_error(2, 2)));
    }
    for (; REFUSED; (void)REFUSED) {
    }
    __extension__ typedef float C __attribute__((swift_error(2, 2)));
    C c;
}

/* a diagnosed statement of any kind after a refused one, and more after */
void mixed()
{
    typedef float A __attribute__((swift_error(2, 2)));
    break;
    typedef float B __attribute__((swift_error(2, 2)));
}

/* refused heads: the rest of the head and the body all the same, and what
   they declare is not reported as undeclared */
void heads(int (&a)[2])
{
    switch (REFUSED) {
    case 1:
        typedef float A __attribute__((swift_error(2, 2)));
    }
    switch (int s = REFUSED) {
    default:
        s++;
    }
    if (int t = REFUSED)
        t++;
    while (int w = REFUSED)
        w++;
    for (typedef float B __attribute__((swift_error(2, 2))); REFUSED;
         (void)REFUSED) {
        typedef float C __attribute__((swift_error(2, 2)));
    }
    do {
        typedef float D __attribute__((swift_error(2, 2)));
    } while (REFUSED);
    for (auto x : (REFUSED, a))
        x++;
    for (auto [y, z] : (REFUSED, a))
        y++;
}

typedef float Matrix __attribute__((swift_error(2, 2)));
#define REFUSE(n) typedef float n __attribute__((swift_error(2, 2)))

/* a function-try-block's handlers after its refused body */
void function_try()
try {
    REFUSE(A);
} catch (int) {
    REFUSE(B);
} catch (...) {
    REFUSE(C);
}

/* every mem-initializer, and the body after them */
struct Initialized {
    int a, b;
    Initialized() : a(REFUSED), b(REFUSED)
    {
        REFUSE(A);
    }
};

/* every parameter, and every attribute */
void parameters(int a __attribute__((swift_error(2, 2))),
                int b __attribute__((swift_error(2, 2))));
__attribute__((swift_error(2, 2), diagnose_if(true, "", "error"))) int both;

/* every member of a specialization, and no error for using one */
template <class T> struct Members {
    typename T::nope a;
    typename T::neither b;
    T c;
};
int use_members()
{
    Members<int> m;
    return m.c + m.a;
}

/* the body of a definition with a misplaced specifier */
struct Owner {
    void member();
};
virtual void Owner::member()
{
    REFUSE(A);
}
explicit void stray()
{
    REFUSE(B);
}

/* every base-specifier */
struct Good {};
typedef int Number;
struct Later;
struct Repeated : Good, Number, Later, Good {};

/* every member of an anonymous union, and the others' names bound */
void anonymous()
{
    union {
        int shown;
        struct Inner {} inner;
        void hidden();
        static int counted;
    };
    shown = 1;
}

/* every base of an instantiation */
template <class T, class U> struct Based : T, U {};
Based<int, float> based;

/* every member of an explicit instantiation */
template <class T> struct Explicit {
    void one() { T::nope(); }
    void two() { T::neither(); }
};
template struct Explicit<int>;

/* every operand of an asm, both substatements of an if consteval, and
   every name and member of a structured binding */
void operands(int a, int b)
{
    asm("" : "bad"(a), "=r"(1) : "=r"(b), "r"(nothing_here));
    if consteval {
        REFUSE(A);
    } else {
        REFUSE(B);
    }
}
class Sealed {
    int hidden;
    int secret;
};
struct Twice {
    int x, y, z;
};
void bindings(Sealed s, Twice t)
{
    auto [p, q] = s;
    int u, v;
    auto [u, v, w] = t;
}

/* in an instantiation: every mem-initializer, every statement that
   declares nothing, and every handler */
template <class T> struct Body {
    int a, b;
    Body() : a(T::first), b(T::second)
    {
        T::third();
        {
            T::fourth();
        }
        try {
        } catch (int) {
            T::fifth();
        } catch (...) {
            T::sixth();
        }
        T::seventh();
    }
};
Body<int> body;

/* every parameter of a check over them */
struct Missing;
void incomplete(Missing a, Missing b) {}
void defaults(int a = 0, int b, int c);
void again(int a = 1, int b = 2);
void again(int a = 3, int b = 4);
template <class T, class T, class U, class U> struct Twice2;
template <class T = int, class U, class V> struct Order;
int main(char, int) { return 0; }

/* both indices of a range designator */
int range[4] = {[nothing_first ... nothing_last] = 1};

/* every index after a failed offsetof step, and after a failed type */
struct Grid {
    int cell[2][2];
};
int step = __builtin_offsetof(Grid, absent[nothing_index]);
int indices = __builtin_offsetof(Grid, cell[nothing_one][nothing_two]);
int typed = __builtin_offsetof(int, cell[nothing_three]);

/* every bound of a new-type-id after a failed part */
void bounds()
{
    new __typeof__(nothing_type)[nothing_outer][nothing_inner];
    new int[nothing_a][nothing_b][nothing_c];
    new void[1][nothing_d];
}
