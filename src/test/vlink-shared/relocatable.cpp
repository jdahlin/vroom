// compiled twice (-DOTHER) and joined by vlink -r: the second copy of `shared` is dropped, not what its debug
// information says of it (compiler-rt's libFuzzer archive)
inline int shared(int n)
{
    static int calls;
    return calls += n;
}
int other();
#ifdef OTHER
int other() { return shared(2); }
#else
int main() { return shared(1) + other() == 4 ? 0 : 1; }
#endif
