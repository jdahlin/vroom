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
