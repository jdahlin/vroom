//% flags -frtti
/* cxx-run-requires: os!=windows */
/* (the Itanium ABI's functions and names) */
/* [abi:rtti], [impl.clang]: the translation unit that defines the key
   function of __cxxabiv1::__fundamental_type_info emits the std::type_info
   objects of the fundamental types and of pointers and pointers to const to
   them (_ZTI T, _ZTS T; the run-time library has none of its own).  The
   symbols are clang's; words are read by hand. */
namespace std {
class type_info {
public:
  virtual ~type_info();
  const char *__type_name;
};
type_info::~type_info() {}
} // namespace std

extern "C" {
extern const void *const _ZTVN10__cxxabiv117__class_type_infoE[4] = {};
extern const void *const _ZTVN10__cxxabiv120__si_class_type_infoE[4] = {};
extern const void *const _ZTVN10__cxxabiv119__pointer_type_infoE[4] = {};
extern const void *const _ZTIv[2];
extern const void *const _ZTIDn[2];
extern const void *const _ZTIi[2];
extern const void *const _ZTIPv[4];
extern const void *const _ZTIPKi[4];
extern const void *const _ZTSPKi[];
extern const void *const _ZTVN10__cxxabiv123__fundamental_type_infoE[];
}

namespace __cxxabiv1 {
class __fundamental_type_info : public std::type_info {
public:
  virtual ~__fundamental_type_info();
};
__fundamental_type_info::~__fundamental_type_info() {}
} // namespace __cxxabiv1

int main()
{
  if (_ZTIi[0] != _ZTVN10__cxxabiv123__fundamental_type_infoE + 2)
    return 1;
  const char *name = static_cast<const char *>(_ZTIi[1]);
  if (name[0] != 'i' || name[1] != 0)
    return 2;
  if (_ZTIPKi[0] != _ZTVN10__cxxabiv119__pointer_type_infoE + 2)
    return 3;
  if (reinterpret_cast<unsigned long>(_ZTIPKi[2]) != 1)
    return 4;
  if (_ZTIPKi[3] != static_cast<const void *>(&_ZTIi))
    return 5;
  if (reinterpret_cast<unsigned long>(_ZTIPv[2]) != 0 ||
      reinterpret_cast<const void *>(_ZTIPv[3]) != &_ZTIv)
    return 6;
  const char *n = reinterpret_cast<const char *>(&_ZTSPKi);
  if (n[0] != 'P' || n[1] != 'K' || n[2] != 'i' || n[3] != 0)
    return 7;
  (void)_ZTIDn;
  return 0;
}
