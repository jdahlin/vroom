/* cxx-run-flags: -std=c++20 */
// [ext:gnu_attributes]: several attribute-specifiers after a function
// declarator all appertain to the function, visibility too.
extern "C" int first() __attribute__((__used__)) __attribute__((visibility("hidden")));
extern "C" int second() __attribute__((visibility("hidden"))) __attribute__((used));
int third() __attribute__((used)) __attribute__((visibility("hidden"))) __attribute__((weak));
int first() { return 1; }
int second() { return 2; }
int third() { return 3; }
int main() { return first() + second() + third() - 6; }
