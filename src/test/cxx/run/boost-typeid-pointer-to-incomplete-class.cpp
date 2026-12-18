/* cxx-run-flags: -frtti */
/* [expr.typeid]: typeid of a pointer to an incomplete class (boost/exception's
   type_name<T>): __pointer_type_info with __incomplete_mask (8), naming the
   class's type_info object, which another translation unit defines (here,
   by its symbol; the C++ run time is not linked). */
namespace std {
class type_info {
public:
    virtual ~type_info();
    const char *name_;
};
} // namespace std
extern "C" {
const void *_ZTI5tag_t[2] = {nullptr, "5tag_t"};
const void *_ZTVN10__cxxabiv119__pointer_type_infoE[4];
}
struct tag_t;
const std::type_info &f() { return typeid(tag_t *); }
int main()
{
    const void *const *info = reinterpret_cast<const void *const *>(&f());
    /* vptr, name, flags, pointee */
    if (reinterpret_cast<unsigned long>(info[2]) != 8)
        return 1;
    if (info[3] != static_cast<const void *>(_ZTI5tag_t))
        return 2;
    return 0;
}
