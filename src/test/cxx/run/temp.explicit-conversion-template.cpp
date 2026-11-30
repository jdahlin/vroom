// [temp.explicit]/3, [temp.mem]/5: an explicit instantiation of a conversion
// function template of a class (no decl-specifier-seq, not a constructor)
struct A {
  int v = 4;
  template <class T> operator T*();
};
template <class T> A::operator T*() { return reinterpret_cast<T*>(&v); }
template <> A::operator char*() { return nullptr; }
template A::operator void*();

int main() {
  A a;
  int* ip = a.operator int*();
  void* vp = a;
  if (static_cast<char*>(a) != nullptr || vp != ip)
    return 1;
  return *ip;
}
