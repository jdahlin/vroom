// an implementation unit imports its interface: hidden() is its module's
module math.integers;
int from_implementation(int x) { return hidden(x) * module_linkage(2); }
int module_linkage(int x) { return x * 10; }
