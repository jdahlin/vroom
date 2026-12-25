/* cxx-run-flags: -fno-sema2 */
/* [temp.inst]/4: "the initialization (and any associated side effects) of a
   static data member does not occur unless the static data member is itself
   used in a way that requires the definition of the static data member to
   exist": which initializers run, printed from them.  A use in a function that
   nothing calls is such a use, if the function is not itself a template's.
   Those that run do so in the order of the declarations; the standard leaves
   that of the instantiated ones open ([basic.start.dynamic]/1), and clang's
   is another. */
#include <stdio.h>

static int next(const char *which)
{
    printf("%s\n", which);
    return 1;
}
struct Object {
    int value = 1;
    Object(const char *which) { next(which); }
    ~Object() { printf("destroyed\n"); }
};
template <class T> struct Members {
    static inline int used = next("used"), unused = next("wrong: unused");
    static inline int in_called = next("in a called member"),
                      in_uncalled = next("wrong: in an uncalled member");
    static inline int first = next("named by the next one"),
                      second = first + next("next one");
    static inline int hidden = next("wrong: named by an unneeded one"),
                      unneeded = hidden + next("wrong: unneeded");
    static inline int by_size = next("wrong: in sizeof");
    static inline int by_argument = next("template argument");
    static inline Object object{"object"}, no_object{"wrong: object"};
    static constexpr Object *address = &no_object;
    static inline int in_virtual = next("in a virtual function");
    static inline int in_function = next("in an uncalled function");
    static inline const int constant = next("constant");
    static int outside, unused_outside;
    struct Nested {
        static inline int used = next("nested"), unused = next("wrong: nested");
    };
    static int called() { return in_called; }
    static int uncalled() { return in_uncalled; }
    virtual int function() { return in_virtual; }
};
template <class T> int Members<T>::outside = next("outside its class");
template <class T>
int Members<T>::unused_outside = next("wrong: outside its class");
template <int *P> struct Argument {
    static int get() { return *P; }
};
inline int uncalled_function() { return Members<int>::in_function; }

/* none of these is an implicit instantiation */
struct Plain {
    static inline int unused = next("of a class");
    static inline const int constant = next("constant of a class");
};
template <class T> struct Explicit {
    static inline int unused = next("explicitly instantiated");
};
template struct Explicit<int>;
template <> struct Explicit<long> {
    static inline int unused = next("of a specialization");
    struct Nested {
        static inline int unused = next("nested in a specialization");
    };
};
Explicit<long> specialization;
Explicit<long>::Nested nested_in_specialization;
template <class T> inline int variable = next("wrong: variable template");
template <> inline int variable<int> = next("specialized variable");

int main()
{
    using M = Members<int>;
    M members;
    int sum = M::used + M::called() + M::second + (int)sizeof(M::by_size) +
              Argument<&M::by_argument>::get() + M::object.value +
              members.function() + M::constant + M::outside + M::Nested::used +
              Plain::constant;
    sum += (int)sizeof(variable<long>);
    printf("%d\n", sum);
    return 0;
}
