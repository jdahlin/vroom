/* cxx-run-flags: -std=c++20 -fvisibility=hidden -fvisibility-inlines-hidden */
/* [impl.clang]: -fvisibility=hidden is of the types and definitions of this
   unit: the C++ library's codecvt<char, char, mbstate_t>, a specialization
   declared here and defined there, is not hidden by its argument's class
   having no attribute (Boost.Serialization's codecvt_null did not link) */
struct __mbstate_t {
    int count;
    int value;
};
namespace std __attribute__((visibility("default")))
{
template <class Inside, class Outside, class State> struct codecvt;
template <> struct codecvt<char, char, __mbstate_t> {
    static unsigned long id;
};
}
int main() { return &std::codecvt<char, char, __mbstate_t>::id == nullptr; }
