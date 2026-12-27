#include "sema2-declared-destructor-members.h"
struct TZ::Impl {
  int *count;
  ~Impl() { *count = 7; }
};
alignas(TZ) static unsigned char storage[sizeof(TZ)];
inline void *operator new(decltype(sizeof 0), void *p) noexcept { return p; }
TZ *make(int *count) {
  TZ *z = new (storage) TZ;
  z->impl.p = new TZ::Impl{count};
  return z;
}
TZ::~TZ() {}
