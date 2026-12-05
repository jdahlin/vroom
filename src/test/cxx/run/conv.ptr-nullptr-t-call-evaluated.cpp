// A prvalue of type std::nullptr_t converted to a pointer is evaluated
// when it is no constant: a call's side effects happen ([conv.ptr]/1).
// clang's Sema::getCopyElisionCandidate: return invalidNRVO(), a lambda
// returning nullptr after it reset the named return information.
static int calls;
static decltype(nullptr) reset(int &s) {
    s = 0;
    calls++;
    return nullptr;
}
static const int *f(int &s) {
    auto again = [&] {
        s = -1;
        calls++;
        return nullptr;
    };
    if (s > 10)
        return again();
    if (s > 1)
        return reset(s);
    return &s;
}
static int *g = reset(*new int(4));
int main() {
    if (g || calls != 1)
        return 1;
    int s = 5;
    if (f(s) || s != 0 || calls != 2)
        return 2;
    s = 20;
    if (f(s) || s != -1 || calls != 3)
        return 3;
    return f(s) == &s ? 0 : 4;
}
