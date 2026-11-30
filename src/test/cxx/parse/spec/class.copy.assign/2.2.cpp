// [class.copy.assign] Example 2, part 2 (paragraph 4), work/spec/cxx-spec/class/class.copy.assign.md
// needs: P5
// status: well-formed (as far as the example says)

struct S {
  int a;
  S& operator=(const S&) = default;
  S& operator=(S&&) = default;
};
