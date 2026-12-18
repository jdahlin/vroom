// [temp.mem], [dcl.attr.grammar]/6: clang::reinitializes before a member
// function template (protobuf's RepeatedField::Assign): a diagnostic-only attribute
template <typename T> struct R {
  T v = 0;
  [[clang::reinitializes]] void Clear() { v = 0; }
  template <typename It>
  [[clang::reinitializes]] void Assign(It b, It e);
};
template <typename T>
template <typename It>
void R<T>::Assign(It b, It e) { v = 0; for (; b != e; ++b) v += *b; }
int main()
{
    R<int> r;
    int a[2] = {1, 2};
    r.Assign(a, a + 2);
    if (r.v != 3)
        return 1;
    r.Clear();
    return r.v;
}
