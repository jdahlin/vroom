// a value computed before an invoke and read only in its landing pad: the record
// passes' liveness must see the pad's reads, or the definition is dropped as dead
int __attribute__((noinline)) f(int k) { if (k) throw 1; return 5; }
int main(int argc, char **) {
    int r = f(0) + argc;
    try { f(1); } catch (...) { return r == 6 ? 0 : 1; }
    return 2;
}
