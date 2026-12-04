// [basic.lookup]/4: a bit-field hides an enumeration of its name declared in
// the class (clang's Decl::IdentifierNamespace); the elaborated name still
// finds the enumeration.
struct D {
  enum IdentifierNamespace { A = 1, B = 2 };
  unsigned IdentifierNamespace : 14;
  unsigned Other : 2;
  int f() const { return IdentifierNamespace + (enum IdentifierNamespace)B; }
};
int main() { D d{}; d.IdentifierNamespace = 3; return d.f() == 5 && sizeof(D) == 4 ? 0 : 1; }
