// [class.copy.elision]/3 (cwg1579): a returned local is first tried as an
// rvalue, so a constructor taking int&& wins over a deleted const int&.
struct S {
    S(const int &) = delete;
    S(int &&v) : value(v) {}
    int value;
};
S make()
{
    int i = 7;
    return i;
}
int main() { return make().value == 7 ? 0 : 1; }
