/* cxx-run-flags: -std=c++20 */
/* What a template keeps as written and reads again where it is instantiated,
   in a later declaration of the translation unit: by then the analysis has
   given back the syntax of the declarations before (SyntaxRelease), so each
   of these is kept when its template is analysed.  And a function's name is
   spelled from the declarator of its definition, as clang's is. */
extern "C" int printf(const char *, ...);
typedef int I;

struct Outside {
    void member(I a);
    template <class T> void pattern(T, I);
};
int between_declarations;
void Outside::member(int) { printf("%s\n", __PRETTY_FUNCTION__); }
template <class T> void Outside::pattern(T, int)
{
    printf("%s\n", __PRETTY_FUNCTION__);
}

/* [dcl.pre]/6: a static_assert of a class template and of a templated body */
template <class T> struct Sized {
    static_assert(sizeof(T) >= 1, "a complete type");
    friend int size_of(Sized) { return sizeof(T); }
    template <class U> friend struct Other;
};
template <class T> int checked(T t)
{
    static_assert(sizeof(T) <= 16, "small");
    return static_cast<int>(sizeof t);
}

/* a call whose callee depends on T: the default argument that names the
   caller is made where the caller is instantiated */
const char *here(const char *name = __builtin_FUNCTION()) { return name; }
template <class T> const char *dependent(T t, const char *name = __builtin_FUNCTION())
{
    return name;
}
template <class T> const char *caller(T t) { return dependent(t); }

/* a generic lambda of an ordinary function, called after it */
auto generic()
{
    return [](auto x) {
        printf("%s\n", __PRETTY_FUNCTION__);
        return x;
    };
}

/* a local class of a function template */
template <class T> int local(T t)
{
    /* (how its name spells the function it is in is not checked here) */
    struct Inside {
        const char *name() { return __PRETTY_FUNCTION__; }
    };
    printf("%d\n", Inside().name()[0] != 0);
    return static_cast<int>(sizeof t);
}

/* a member of a partial specialization, defined after it */
template <class T> struct Partial;
template <class T> struct Partial<T *> {
    const char *name();
};
int between_partial;
template <class T> const char *Partial<T *>::name() { return __PRETTY_FUNCTION__; }

/* [dcl.fct.def.default]: defaulted after its first declaration */
struct Defaulted {
    Defaulted(const char *name = __builtin_FUNCTION());
    const char *name;
};
Defaulted::Defaulted(const char *name) : name(name) {}
struct Holds {
    Holds();
    Defaulted held;
};
Holds::Holds() = default;

/* a function that is no template but is defined in one: a friend a class
   template defines (how its name spells the class is not checked here) */
template <class T> class Pointer {
    T *held = nullptr;
    friend const char *dereferenced(const Pointer &a)
    {
        return __PRETTY_FUNCTION__;
    }
};

/* [impl.clang] a class template's member is spelled as its class declares
   it, whatever its definition writes: a member, a constructor, a nested
   class's member, a member template, one with an auto parameter; and a
   member template of an explicit specialization */
template <class T> struct Members {
    template <class U> const char *specialized(U);
    const char *member(T, I);
    Members(I, const char **out);
    struct Nested {
        const char *member(I);
    };
    template <class U> const char *member_template(U, I);
    const char *abbreviated(auto, I);
};
int between_members;
template <> template <class U> const char *Members<int>::specialized(U)
{
    return __PRETTY_FUNCTION__;
}
template <class T> const char *Members<T>::member(T, int)
{
    return __PRETTY_FUNCTION__;
}
template <class T> Members<T>::Members(int, const char **out)
{
    *out = __PRETTY_FUNCTION__;
}
template <class T> const char *Members<T>::Nested::member(int)
{
    return __PRETTY_FUNCTION__;
}
template <class T>
template <class U>
const char *Members<T>::member_template(U, int)
{
    return __PRETTY_FUNCTION__;
}
template <class T> const char *Members<T>::abbreviated(auto, int)
{
    return __PRETTY_FUNCTION__;
}
/* ... and a free template and an ordinary class's member template as their
   definitions write them */
struct Ordinary {
    template <class U> const char *member_template(U, I);
};
template <class U> const char *Ordinary::member_template(U, int)
{
    return __PRETTY_FUNCTION__;
}
template <class U> const char *free_template(U, I);
template <class U> const char *free_template(U, int)
{
    return __PRETTY_FUNCTION__;
}

/* [impl.clang] a template's specialization is spelled from the last
   declaration of the template there was when the specialization was made,
   by a use or only by naming it: before the definition that is an earlier
   declaration, after it the definition, or a declaration after that */
typedef int J;
typedef const char *C;
template <class T> C used_first(T, I);
C use_first()
{
    return used_first(1, 1);
}
template <class T> C used_first(T, int)
{
    return __PRETTY_FUNCTION__;
}
C use_first_later()
{
    return used_first('c', 1);
}
template <class T> C declared_twice(T, I);
template <class T> C declared_twice(T, J);
C use_twice()
{
    return declared_twice(1, 1);
}
template <class T> C declared_twice(T, int)
{
    return __PRETTY_FUNCTION__;
}
template <class T> C used_between(T, I);
C use_between()
{
    return used_between(1, 1);
}
template <class T> C used_between(T, J);
template <class T> C used_between(T, int)
{
    return __PRETTY_FUNCTION__;
}
template <class T> C only_named(T, I);
decltype(only_named(1, 1)) *named_unevaluated;
template <class T> C only_named(T, int)
{
    return __PRETTY_FUNCTION__;
}
template <class T> C declared_after(T, int)
{
    return __PRETTY_FUNCTION__;
}
template <class T> C declared_after(T, I);
template <class T> I result_spelled(T);
I result_used = result_spelled(1);
const char *result_name;
template <class T> int result_spelled(T)
{
    result_name = __PRETTY_FUNCTION__;
    return 0;
}
struct Early {
    template <class U> C in_class(U, I);
    C call()
    {
        return in_class(1, 1);
    }
    template <class U> static C outside(U, I);
};
C use_outside()
{
    return Early::outside(1, 1);
}
template <class U> C Early::in_class(U, int)
{
    return __PRETTY_FUNCTION__;
}
template <class U> C Early::outside(U, int)
{
    return __PRETTY_FUNCTION__;
}
namespace early {
template <class T> C in_namespace(T, I);
}
C use_namespace()
{
    return early::in_namespace(1, 1);
}
template <class T> C early::in_namespace(T, int)
{
    return __PRETTY_FUNCTION__;
}

/* a member template of a class nested in a class: its own declaration is
   kept, not the member-declaration of the nested class around it */
template <class T> struct Outer {
    struct Nested {
        template <class U> C inside(U)
        {
            return __PRETTY_FUNCTION__;
        }
        template <class U> C outside(U, I);
        template <class U> Nested(U, C *out)
        {
            *out = __PRETTY_FUNCTION__;
        }
        template <class U> operator U()
        {
            converted = __PRETTY_FUNCTION__;
            return U();
        }
        C converted;
    };
};
template <class T>
template <class U>
C Outer<T>::Nested::outside(U, int)
{
    return __PRETTY_FUNCTION__;
}
struct OrdinaryOuter {
    struct Nested {
        template <class U> C member(U, I);
        C call()
        {
            return member(1, 1);
        }
    };
};
template <class U> C OrdinaryOuter::Nested::member(U, int)
{
    return __PRETTY_FUNCTION__;
}
/* [impl.clang] a specialization a template's body names is spelled from
   the declaration that body's lookup found: the last one before the body */
template <class T> C found_defined(T, I)
{
    return __PRETTY_FUNCTION__;
}
template <class T> C finds_defined(T t)
{
    return found_defined(t, 1);
}
template <class T> C found_defined(T, J);
template <class T> C found_declared(T, I);
template <class T> C finds_declared(T t)
{
    return found_declared(t, 1);
}
template <class T> C found_declared(T, int)
{
    return __PRETTY_FUNCTION__;
}

/* a member of an explicit specialization of a class template, defined
   outside: its own declarator, and no other specialization's */
template <class T> struct Specialized {
    template <class U> C member(U, T)
    {
        return __PRETTY_FUNCTION__;
    }
    template <class U> Specialized(U, T, C *out)
    {
        *out = __PRETTY_FUNCTION__;
    }
    C abbreviated(auto, T)
    {
        return __PRETTY_FUNCTION__;
    }
    struct Nested {
        template <class U> C member(U, T)
        {
            return __PRETTY_FUNCTION__;
        }
    };
};
template <> template <class U> C Specialized<long>::member(U, long)
{
    return __PRETTY_FUNCTION__;
}
template <>
template <class U>
Specialized<long>::Specialized(U, long, C *out)
{
    *out = __PRETTY_FUNCTION__;
}
template <> C Specialized<long>::abbreviated(auto, long)
{
    return __PRETTY_FUNCTION__;
}
template <>
template <class U>
C Specialized<long>::Nested::member(U, long)
{
    return __PRETTY_FUNCTION__;
}

int main()
{
    Outside o;
    o.member(1);
    o.pattern(1.5, 2);
    Sized<int> s;
    printf("%d %d\n", size_of(s), checked('c'));
    printf("%s %s\n", here(), caller(1));
    auto g = generic();
    g(1);
    g('c');
    local(1L);
    printf("%s\n", Partial<int *>().name());
    printf("%s\n", Holds().held.name);
    Pointer<int> pointer;
    printf("%d\n", dereferenced(pointer)[0] != 0);
    const char *constructed = "";
    printf("%s\n", Members<int>(1, &constructed).specialized(1));
    Members<long> members(1, &constructed);
    printf("%s\n%s\n", members.member(1, 2), constructed);
    printf("%s\n", Members<long>::Nested().member(1));
    printf("%s\n", members.member_template('c', 1));
    printf("%s\n", members.abbreviated(1.5, 1));
    printf("%s\n%s\n", Ordinary().member_template(1, 2), free_template(1, 2));
    printf("%s\n%s\n", use_first(), use_first_later());
    printf("%s\n%s\n", use_twice(), use_between());
    printf("%s\n%s\n", only_named(1, 1), declared_after(1, 1));
    result_spelled(1);
    printf("%s\n", result_name);
    printf("%s\n%s\n%s\n", Early().call(), use_outside(),
           Early::outside('c', 1));
    printf("%s\n%s\n", use_namespace(), early::in_namespace('c', 1));
    C made = "";
    Outer<int>::Nested nested(1, &made);
    printf("%s\n%s\n%s\n", nested.inside(1), nested.outside(1, 1), made);
    (void)static_cast<long>(nested);
    printf("%s\n%s\n", nested.converted, OrdinaryOuter::Nested().call());
    printf("%s\n%s\n", finds_defined(1), finds_declared('c'));
    C primary = "";
    C explicit_ = "";
    Specialized<int> of_int(1, 1, &primary);
    Specialized<long> of_long(1, 1L, &explicit_);
    printf("%s\n%s\n%s\n%s\n", of_int.member(1, 1), primary,
           of_int.abbreviated(1, 1), Specialized<int>::Nested().member(1, 1));
    printf("%s\n%s\n%s\n%s\n", of_long.member(1, 1L), explicit_,
           of_long.abbreviated(1, 1L),
           Specialized<long>::Nested().member(1, 1L));
    return 0;
}
