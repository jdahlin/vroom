/* [temp.dep.type], [temp.res]: in a class template, an alias of an alias
   template's specialization whose arguments name the class's members is
   dependent: Inlined::Annotate(n); in a nested class's constructor is an
   expression (abseil's FixedArray InlinedStorage, which an earlier version
   of the fix for AB::Without<B> broke) */
template <bool B, class T, class F> struct cond { using type = T; };
template <class T, class F> struct cond<false, T, F> { using type = F; };
template <bool B, class T, class F> using cond_t = typename cond<B, T, F>::type;
int touched = 0;
template <class T, int N> struct Fixed {
  static constexpr int inline_elements = N;
  struct Some { static void Annotate(int n) { touched += n; } };
  struct None { static void Annotate(int) {} };
  using Inlined = cond_t<inline_elements == 0, None, Some>;
  struct Storage : Inlined {
    int n;
    explicit Storage(int n) : n(n) { Inlined::Annotate(n); }
  };
};
int main() {
  Fixed<int, 4>::Storage a(3);
  Fixed<int, 0>::Storage b(5);
  return touched - 3;
}
