/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.type]/6: So::Op names the injected-class-name of a dependent base,
   a member of an unknown specialization */
template <class T> struct Op { int value() const { return 3; } int operator*() const { return 4; } };
template <class T> struct So : private Op<T> { using So::Op::value; using So::Op::operator*; };
int main() { So<int> s; return s.value() + *s - 7; }
