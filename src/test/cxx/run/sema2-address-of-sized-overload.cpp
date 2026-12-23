/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes]: a function with a pass_object_size parameter has no address, so a cast to an integer or an object pointer chooses the other (glibc's fortified printf) */
extern "C" int print(const char *, ...) { return 5; }
extern "C" __attribute__((overloadable)) inline int print(const char *const __attribute__((pass_object_size(1))) f, ...)
{
    return 6;
}
namespace library
{
using ::print;
}
int main()
{
    __SIZE_TYPE__ a = reinterpret_cast<__SIZE_TYPE__>(library::print);
    __SIZE_TYPE__ b = (__SIZE_TYPE__)&print;
    void *c = reinterpret_cast<void *>(&print);
    int (*p)(const char *, ...) = print;
    return !(a == b && c == reinterpret_cast<void *>(p) && reinterpret_cast<int (*)(const char *, ...)>(a)("") == 5);
}
