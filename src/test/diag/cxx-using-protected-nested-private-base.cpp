/* diag-flags: -x c++ -std=c++20 */
/* diag-differs: vcc's wording; clang: 'Seg' is a private member of 'Mid' */
class Base { protected: struct Seg { static constexpr int k = 1; }; };
struct Mid : Base { using Base::Seg; };
struct Derived : private Mid {};
int main() { return Derived::Seg::k - 1; }
