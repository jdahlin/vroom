/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.arg.explicit]: a qualified template-id called, with arguments and
   with none, in a template too */
namespace n
{
template<class T> T twice(T x) { return x + x; }
template<class T> int size() { return int(sizeof(T)); }
}
template<class T> int use(T x) { return n::twice<T>(x) + n::size<T>(); }
int main() { return n::twice<int>(2) == 4 && use<char>(1) == 3 ? 0 : 1; }
