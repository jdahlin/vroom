/* [diff.cpp17.over]/1: before C++20 an operator== is no candidate for its
   operands reversed, nor for != */
//% flags -std=c++14
struct Number {
    int value;
    operator int() const { return value; }
};
bool operator==(const Number &a, int b) { return b == a; }
struct Opaque {
};
bool operator==(Opaque, Opaque) { return true; }
template <class T> auto differ(T a, T b) -> decltype(a != b) { return false; }
char differ(...) { return 1; }
int main()
{
    Number three = {3};
    if (!(three == 3) || three == 4)
        return 1;
    if (sizeof(differ(Opaque(), Opaque())) != sizeof(char) ||
        differ(Opaque(), Opaque()) != 1)
        return 2;
    return 0;
}
