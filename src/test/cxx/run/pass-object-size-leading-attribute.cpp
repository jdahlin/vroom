// clang accepts pass_object_size before the parameter's decl-specifier-seq
// as after its declarator (declarations only: the mangling of a defined
// pass_object_size function is not followed yet).
int leading(__attribute__((pass_object_size(0))) const void *p);
int trailing(const void *p __attribute__((pass_object_size(0))));
int main() { return 0; }
