/* cxx-run-flags: -fvisibility=hidden -frtti */
/* [impl.clang] type_visibility("default") (libc++abi's _LIBCXXABI_TYPE_VIS)
   on a class under -fvisibility=hidden: its virtual table and type_info
   objects are default, its member functions stay hidden. */

extern "C" {
extern const void *const _ZTVN10__cxxabiv117__class_type_infoE[4] = {};
}

struct __attribute__((__type_visibility__("default"))) A {
  virtual ~A();
  virtual int f();
};
A::~A() {}
int A::f() { return 1; }

int main()
{
  A a;
  if (a.f() != 1)
    return 1;
  return 0;
}
