// [expr.new] Example 7 (paragraph 27), work/spec/cxx-spec/expr/expr.new.md
// needs: P7 (std::size_t is not declared)
// status: annotated

struct S {
  // Placement allocation function:
  static void* operator new(std::size_t, std::size_t);

  // Usual (non-placement) deallocation function:
  static void operator delete(void*, std::size_t);
};

S* p = new (0) S;   // error: non-placement deallocation function matches // semantic
                    // placement allocation function
