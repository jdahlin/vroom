/* cxx-run-flags: -std=c++20 */
/* [ext:clang_builtin_operator_new]: the usual functions are found beside operator templates */
void operator delete(void *, __SIZE_TYPE__);
void *operator new(__SIZE_TYPE__);
struct Arena {
};
template <class T> void operator delete(void *, T *, int) {}
template <class T> void *operator new(__SIZE_TYPE__, T &, int) { return nullptr; }
int main()
{
    void *p = __builtin_operator_new(8);
    void *q = __builtin_operator_new(4);
    bool made = p && q;
    __builtin_operator_delete(p);
    __builtin_operator_delete(q);
    return !made;
}
