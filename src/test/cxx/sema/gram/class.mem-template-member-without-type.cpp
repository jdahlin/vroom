// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.mem]: only a constructor, destructor or conversion function
// omits the type; in a class template's specialization a member named by
// a plain identifier with only static before it has none.
template <typename> struct bs {
  bs() {}
  static int *member();
  static member(); // expected-error {{a type specifier is required for all declarations}}
};
bs<int> test() {
  return bs<int>();
}
