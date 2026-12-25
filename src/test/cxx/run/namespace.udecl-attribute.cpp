/* clang takes an attribute-specifier-seq before a using-declaration */
//% flags -std=c++20
int x;
namespace n {
[[deprecated]] using ::x;
}
int y = n::x;
int main() { return y; }
