// clang folds __builtin_object_size of a pointer into what a call returned:
// the maximum estimates (types 0 and 1) are (size_t)-1, the minimum ones
// (types 2 and 3) 0.
struct S {
    const char *name;
};
S invalid_base();

constexpr unsigned long bos0 = __builtin_object_size(invalid_base().name, 1);
static_assert(bos0 == static_cast<unsigned long>(-1));
constexpr unsigned long bos2 = __builtin_object_size(invalid_base().name, 2);
static_assert(bos2 == 0);

int main()
{
    return 0;
}
