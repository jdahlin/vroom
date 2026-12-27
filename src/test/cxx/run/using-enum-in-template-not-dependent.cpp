// [enum.udecl]/1, [temp.alias]/2, [temp.dep.type]/9, /10: a using-enum-declaration
// in a template names a type that is not dependent when the name resolves to
// one: an alias template's specialization that is the enumeration whatever its
// argument, a typedef member of the template that names an enumeration, a
// namespace's enumeration; and (definition only, [temp.local]/9) a member of a
// non-dependent base that hides the template-parameter's name.
enum class E { a = 5 };
enum class G { g = 2 };
enum class H { h = 7 };
namespace ns {
enum class K { k = 11 };
}

template <class> using Always = E;
template <class T> using Twice = Always<T>;

template <class T> struct X {
  using enum Twice<T>;
  using Local = G;
  using enum Local;
  typedef H HH;
  using enum HH;
  using enum ns::K;
  static int get() {
    return static_cast<int>(a) + static_cast<int>(g) + static_cast<int>(h) +
           static_cast<int>(k) + static_cast<int>(sizeof(T));
  }
};

struct B {
  enum T { t };
};
template <class T> struct D : B {
  using enum T;
};

template <class T> int local() {
  using V = E;
  using enum V;
  return static_cast<int>(a) + static_cast<int>(sizeof(T));
}

int main() {
  return X<char>::get() == 5 + 2 + 7 + 11 + 1 && local<short>() == 5 + 2 ? 0 : 1;
}
