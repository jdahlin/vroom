/* cxx-run-vflags: -fvir-cxx=only */
/* [ext:gnu_zero_length_array] a class of only zero-length arrays, or of such
   classes, is complete and takes no bytes (cppgc's AgeTable and
   CagedHeapLocalData) */
typedef __SIZE_TYPE__ size_t;
inline void *operator new(size_t, void *p) noexcept { return p; }
enum class Age : unsigned char { a, b };
class AgeTable final {
  static constexpr __SIZE_TYPE__ k = 4;
 public:
  Age get(__SIZE_TYPE__ i) const { return table_[i]; }
  void set(__SIZE_TYPE__ i, Age v) { table_[i] = v; }
  static AgeTable &at(void *p) { return *static_cast<AgeTable *>(p); }
 private:
  Age table_[0];
};
struct Data final { static Data *get(void *p) { return reinterpret_cast<Data *>(p); } AgeTable age_table; };
struct Holder { int a; Data d; int b; };
struct Flex { AgeTable t[4]; };
static_assert(sizeof(AgeTable) == 1);
static_assert(sizeof(Data) == 1);
static_assert(sizeof(Holder) == 12);
static_assert(sizeof(Flex) == 4);
static_assert(sizeof(AgeTable[3]) == 3);
static_assert(__builtin_offsetof(Holder, b) == 8);
static_assert(__is_empty(AgeTable) == false);
static int take(Holder h, Data, int z) { return h.a + h.b + z; }
int main() {
  unsigned char buf[16] = {0};
  Data *d = new (buf) Data;
  d->age_table.set(3, Age::b);
  Holder h{1, {}, 2};
  Holder g = h;
  Data local;
  Data copy = local;
  (void)copy;
  return take(g, local, 4) - 7 + (buf[3] != 1) + (Data::get(buf)->age_table.get(3) != Age::b);
}
