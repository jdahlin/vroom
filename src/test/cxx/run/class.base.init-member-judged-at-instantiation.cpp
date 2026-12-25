/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.base.init]/9: a template's constructor that leaves a member without a default constructor out is an
// error only if it is instantiated (WTF's WeakHashMap::AddResult)
extern "C" int printf(const char *, ...);
template <class T> struct Map {
    struct Iterator { Iterator(Map &m) : at(&m) {} Map *at; };
    struct Result { Result() : fresh(false) {} Result(Iterator i, bool f) : it(i), fresh(f) {} Iterator it; bool fresh; };
    Result add() { return Result(Iterator(*this), true); }
};
int main() { Map<int> m; auto r = m.add(); printf("%d %d\n", r.fresh, r.it.at == &m); }
