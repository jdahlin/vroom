/* [abi:mangle.abi-tag]: implicit tags, from the type a function returns or a
   variable has; a namespace's abi_tag is not written after its own name or its
   members' */
struct __attribute__((abi_tag("T"))) S {
};
S f() { return S(); }
S g;
// MANGLE: _Z1fB1Tv
// MANGLE: _Z1gB1T
namespace n
{
inline namespace __attribute__((abi_tag("cxx11"))) v
{
void h() {}
int var;
S k() { return S(); }
} // namespace v
} // namespace n
// MANGLE: _ZN1n1v1hEv
// MANGLE: _ZN1n1v3varE
// MANGLE: _ZN1n1v1kB1TEv

/* the return type's tag is left out where the name has it already: a
   parameter's, the enclosing class's, a template specialization's return
   type */
struct __attribute__((abi_tag("U"))) U {
    U get();
};
U pass(U) { return U(); }
U U::get() { return U(); }
template <class X> U make() { return U(); }
template U make<int>();
// MANGLE: _Z4pass1UB1U
// MANGLE: _ZN1UB1U3getEv
// MANGLE: _Z4makeIiE1UB1Uv

/* the tag of an inline namespace is its member classes' (libstdc++'s
   __cxx11, of std::string): what has their type has it in its name, through
   template arguments and pointers to members too, unless the name writes the
   class elsewhere */
namespace lib
{
inline namespace v2 __attribute__((abi_tag("new")))
{
struct String {
    String own();
};
enum Kind { none };
template <class T> struct Box {
};
extern int object;
int object;
} // namespace v2
template <class T> struct List {
    T front();
    String text();
};
String member() { return String(); }
} // namespace lib
namespace lib
{
inline namespace v2
{
struct Later {
};
} // namespace v2
} // namespace lib
lib::String text() { return {}; }
lib::String text(int) { return {}; }
lib::String text(lib::String) { return {}; }
lib::Later later() { return {}; }
lib::Kind kind() { return {}; }
lib::List<lib::String> list() { return {}; }
lib::List<int> numbers() { return {}; }
lib::String *pointer;
int lib::String::*member_pointer;
lib::String lib::String::own() { return {}; }
template <class T> T lib::List<T>::front() { return {}; }
template <class T> lib::String lib::List<T>::text() { return {}; }
template struct lib::List<lib::String>;
template struct lib::List<int>;
struct Holder {
    static lib::String kept;
    operator lib::String();
};
lib::String Holder::kept;
Holder::operator lib::String() { return {}; }
template <class T> lib::String made(T) { return {}; }
template lib::String made(int);
struct __attribute__((abi_tag("A"))) Outer {
    lib::String both();
};
lib::String Outer::both() { return {}; }
lib::List<Outer> two() { return {}; }
Outer pair(lib::List<lib::String>) { return {}; }
lib::String (*function)(Outer);
// MANGLE: _Z14member_pointerB3new
// MANGLE: _Z3twoB1Av
// MANGLE: _Z4kindB3newv
// MANGLE: _Z4listB3newv
// MANGLE: _Z4madeIiEN3lib2v26StringET_
// MANGLE: _Z4pairB1AN3lib4ListINS_2v26StringEEE
// MANGLE: _Z4textB3newi
// MANGLE: _Z4textB3newv
// MANGLE: _Z4textN3lib2v26StringE
// MANGLE: _Z5laterB3newv
// MANGLE: _Z7numbersv
// MANGLE: _Z7pointerB3new
// MANGLE: _Z8functionB1AB3new
// MANGLE: _ZN3lib2v26String3ownEv
// MANGLE: _ZN3lib4ListIiE4textB3newEv
// MANGLE: _ZN3lib4ListIiE5frontEv
// MANGLE: _ZN3lib4ListINS_2v26StringEE4textEv
// MANGLE: _ZN3lib4ListINS_2v26StringEE5frontEv
// MANGLE: _ZN3lib6memberB3newEv
// MANGLE: _ZN5OuterB1A4bothB3newEv
// MANGLE: _ZN6Holder4keptB3newE
// MANGLE: _ZN6HoldercvN3lib2v26StringEEv

/* what is local to a function has the tags of its type that the function's
   own encoding does not spell: B3new is not in _Z4keptIN3lib2v26StringEE.. */
template <class T> T &kept(T)
{
    static T value;
    return value;
}
template <class T> struct Keeps {
    T &get()
    {
        static T value;
        return value;
    }
};
inline int tagged(Outer)
{
    static Outer value;
    static lib::String other;
    return sizeof(value) + sizeof(other);
}
template <class T> int local_class(T t)
{
    struct Local {
        T member(T)
        {
            static T value;
            return value;
        }
    };
    auto closure = [] {
        static lib::String value;
        return value;
    };
    closure();
    Local().member(t);
    return 0;
}
inline int uses = (kept(lib::String()), kept(Outer()), Keeps<lib::String>().get(), tagged({}),
                   local_class(lib::String()), local_class(Outer()), 0);

/* a template and a value among the arguments bring theirs */
template <template <class> class> struct Takes {
};
template <auto> struct Value {
};
lib::String of_template(Takes<lib::v2::Box>) { return {}; }
Takes<lib::v2::Box> template_of() { return {}; }
lib::String of_value(Value<lib::none>) { return {}; }
Value<lib::none> value_of() { return {}; }
lib::String of_address(Value<&lib::v2::object>) { return {}; }

/* each type is looked at once: this one names its innermost 2^40 times */
template <class A, class B> struct Two {
};
template <int n> struct Nested {
    using Type = Two<typename Nested<n - 1>::Type, typename Nested<n - 1>::Type>;
};
template <> struct Nested<0> {
    using Type = lib::String;
};
Nested<40>::Type nested() { return {}; }
Nested<40>::Type nested(lib::String) { return {}; }

/* ignored on a namespace that is not inline */
namespace plain __attribute__((abi_tag("ignored")))
{
struct Class {
};
} // namespace plain
plain::Class not_inline() { return {}; }
// MANGLE: _Z10not_inlinev
// MANGLE: _Z10of_address5ValueIXadL_ZN3lib2v26objectEEEE
// MANGLE: _Z11of_template5TakesIN3lib2v23BoxEE
// MANGLE: _Z11template_ofB3newv
// MANGLE: _Z6nestedB3newv
// MANGLE: _Z6nestedN3lib2v26StringE
// MANGLE: _Z8of_value5ValueILN3lib2v24KindE0EE
// MANGLE: _Z8value_ofB3newv
// MANGLE: _ZZ11local_classI5OuterB1AEiT_EN5Local6memberES0_
// MANGLE: _ZZ11local_classI5OuterB1AEiT_ENKUlvE_clB3newEv
// MANGLE: _ZZ11local_classIN3lib2v26StringEEiT_EN5Local6memberB3newES2_
// MANGLE: _ZZ11local_classIN3lib2v26StringEEiT_ENKUlvE_clB3newEv
// MANGLE: _ZZ4keptI5OuterB1AERT_S1_E5value
// MANGLE: _ZZ4keptIN3lib2v26StringEERT_S3_E5valueB3new
// MANGLE: _ZZ6tagged5OuterB1AE5otherB3new
// MANGLE: _ZZ6tagged5OuterB1AE5value
// MANGLE: _ZZN5KeepsIN3lib2v26StringEE3getEvE5valueB3new
// MANGLE: _ZZZ11local_classI5OuterB1AEiT_EN5Local6memberES0_E5value
// MANGLE: _ZZZ11local_classI5OuterB1AEiT_ENKUlvE_clB3newEvE5valueB3new
// MANGLE: _ZZZ11local_classIN3lib2v26StringEEiT_EN5Local6memberB3newES2_E5valueB3new
// MANGLE: _ZZZ11local_classIN3lib2v26StringEEiT_ENKUlvE_clB3newEvE5valueB3new

/* a function whose return type has tags: the names in its parameters have
   none from their own types, though the return type's are written there */
inline auto counter()
{
    return [](lib::String) { return 1; };
}
lib::String takes_counter(decltype(counter())) { return {}; }
void void_counter(decltype(counter())) {}
// MANGLE: _Z12void_counterZ7counterB3newvEUlN3lib2v26StringEE_
// MANGLE: _Z13takes_counterZ7countervEUlN3lib2v26StringEE_
