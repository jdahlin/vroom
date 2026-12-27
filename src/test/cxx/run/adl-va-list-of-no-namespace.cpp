/* [basic.lookup.argdep]/2, [impl.clang]: x86-64's va_list is of no namespace: the global functions are
   not found beside the one of the caller's namespace. */
int format(char *, const char *, __builtin_va_list) { return 1; }
namespace base
{
int format(char *, const char *, __builtin_va_list) { return 0; }
int print(char *out, const char *how, ...)
{
    __builtin_va_list list;
    __builtin_va_start(list, how);
    int made = format(out, how, list);
    __builtin_va_end(list);
    return made;
}
}
int main() { return base::print(nullptr, ""); }
