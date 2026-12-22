/* cxx-run-flags: -std=c++20 -fsema2 */
/* [lex.nullptr], [conv.ptr]/1: nullptr and objects of std::nullptr_t as
   null pointers, compared, converted and passed.  The exit status is the
   number of wrong values */
typedef decltype(nullptr) null_type;
static_assert(sizeof(null_type) == sizeof(void *));
static_assert(__is_same(decltype(nullptr), null_type));
static_assert(__is_constructible(bool, null_type));
static_assert(!__is_convertible(null_type, bool));
static_assert(__is_convertible(null_type, int *));
static_assert(nullptr == nullptr);
int null_argument(int *p)
{
    return p != nullptr;
}
int kind(null_type)
{
    return 1;
}
int kind(int *)
{
    return 2;
}
int calls;
null_type none()
{
    calls++;
    return nullptr;
}
int *global = nullptr;
int main()
{
    int wrong = 0, value = 0;
    null_type local = nullptr;
    int *p = &value;
    wrong += global != nullptr;
    wrong += p == nullptr;
    p = local;
    wrong += p != nullptr;
    p = none();
    wrong += p != nullptr;
    wrong += calls != 1;
    wrong += null_argument(nullptr);
    wrong += kind(nullptr) != 1;
    wrong += kind(p) != 2;
    wrong += static_cast<bool>(p);
    return wrong;
}
