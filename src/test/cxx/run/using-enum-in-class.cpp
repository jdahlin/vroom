/* [class.mem]/1, [enum.udecl]/2: a using-enum-declaration is a member-declaration;
   its enumerators become members of the class (std::text_encoding). */
struct T {
  enum class id : int { a = 1, b = 2 };
  using enum id;
  id f() const { return b; }
};
int main() { T t; return t.f() == T::b && T::a == T::id::a ? 0 : 1; }
