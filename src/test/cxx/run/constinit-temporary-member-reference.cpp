// [class.temporary]/6: a reference bound to a member of a temporary extends
// the temporary's life; its initialization is constant
struct Inner { int a = 1; int b = 2; };
struct LitType { int value = 5; Inner inner; int v2 = 6; };
constinit const int &subobj_ref = LitType{}.v2;
constinit const int &nested_ref = LitType{}.inner.b;
int main() { return subobj_ref + nested_ref - 8; }
