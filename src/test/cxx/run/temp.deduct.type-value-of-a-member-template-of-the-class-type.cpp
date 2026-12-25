/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.deduct.type]/17: a value deduced for a member template's parameter whose type the class's arguments give is
// of exactly that type
extern "C" int printf(const char *, ...);
enum class Range { All }; enum class Other { All };
template <auto V> struct Box {};
template <class E> struct Ref { int n = 0; Ref(int) {} template <E V> Ref(Box<V>) : n(1) {} };
int take(Ref<Range>) { return 1; }
int take(Ref<Other>) { return 2; }
int main() { printf("%d %d\n", take(Box<Range::All>()), take(Box<Other::All>())); }
