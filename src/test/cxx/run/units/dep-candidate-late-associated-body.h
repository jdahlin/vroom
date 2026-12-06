/* [temp.dep.candidate]: a member body of a class in a header is analysed
   when used, as an instantiation is; hash_value(frames()) finds the
   template of llvm by argument-dependent lookup and sampleprof's own
   functions by ordinary lookup, one declared after the class (LLVM's
   SampleContext::getHashCode). */
namespace llvm {
template <class T> struct ArrayRef {
    T *p;
};
template <class T> unsigned hash_value(ArrayRef<T>) { return 10; }
namespace sampleprof {
struct F {};
static inline unsigned hash_value(const F &) { return 1; }
class C {
    ArrayRef<F> frames() const { return ArrayRef<F>{}; }

  public:
    unsigned g() const { return hash_value(frames()); }
};
static inline unsigned hash_value(const C &) { return 2; }
} // namespace sampleprof
} // namespace llvm
