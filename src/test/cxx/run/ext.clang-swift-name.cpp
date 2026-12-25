/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext:gnu_attributes]: the attributes of Swift's importer say nothing here
struct P { P *f() const __attribute__((swift_name("g()"))) { return nullptr; } int h() const __attribute__((swift_name("__h()"))); } ;
int P::h() const { return 0; }
int main() { return P().h(); }
