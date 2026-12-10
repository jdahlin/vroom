/* cxx-run-flags: -std=c++98 */
/* C++03 [dcl.stc]/2: auto as a storage class in a block; 14.7.2/5: an
   explicit instantiation outside the template's namespace (clang's
   warning) and one with inline (ignored before C++11) */
namespace N {
template <typename T> T twice(T x) { return x + x; }
}
using namespace N;
template int twice<int>(int);
template <typename T> T thrice(T x) { return x * 3; }
template inline long thrice<long>(long);
int main()
{
    auto int n = 20;
    n += twice(1);
    if (n + static_cast<int>(thrice(5L)) != 37)
        return 1;
    return 0;
}
