// a function template specialization named only in a discarded expression is
// used, so it is defined, as clang does
template <bool> void call_new() {}
int main() {
    (void)call_new<true>;
    return 0;
}
