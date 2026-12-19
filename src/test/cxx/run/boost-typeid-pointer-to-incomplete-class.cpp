/* cxx-run-flags: -frtti */
/* [expr.typeid]: typeid of a pointer to an incomplete class (boost/exception's
   type_name<T>): __pointer_type_info with __incomplete_mask (8), naming the
   class's type_info object, internal to this translation unit as clang's
   (an incomplete class has no definition to share; the pointer's flag makes
   the run time compare names). The C++ run time is not linked. */
namespace std {
class type_info {
public:
    virtual ~type_info();
    const char *name_;
};
} // namespace std
extern "C" {
const void *_ZTVN10__cxxabiv119__pointer_type_infoE[4];
const void *_ZTVN10__cxxabiv117__class_type_infoE[4];
}
struct tag_t;
const std::type_info &f() { return typeid(tag_t *); }
int main()
{
    const void *const *info = reinterpret_cast<const void *const *>(&f());
    /* vptr, name, flags, pointee */
    if (reinterpret_cast<unsigned long>(info[2]) != 8)
        return 1;
    const char *name = static_cast<const char *>(
        static_cast<const void *const *>(info[3])[1]);
    if (name[0] != '5' || name[1] != 't' || name[5] != 't' || name[6] != 0)
        return 2;
    return 0;
}
