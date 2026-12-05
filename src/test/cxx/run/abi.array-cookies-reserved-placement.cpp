// [abi:array-cookies]: "No cookie is required if the new operator being used
// is ::operator new[](size_t, void*)": the elements start at the buffer,
// even for a class with a destructor (clang's DeclaratorChunk::ParamInfo
// placed in the Declarator's InlineParams).
extern "C" int printf(const char *, ...);
void *operator new[](decltype(sizeof 0), void *p) noexcept { return p; }

int built;

struct P {
    int *owned = nullptr;
    int id;
    P() : id(++built) {}
    ~P() { delete owned; }
};

int main(int argc, char **)
{
    int bad = 0;
    alignas(P) unsigned char buffer[8 * sizeof(P)];
    P *a = new (buffer) P[4];
    if (static_cast<void *>(a) != buffer || a[0].id != 1 || a[3].id != 4)
        bad |= 1;
    for (int i = 0; i < 4; i++)
        a[i].~P();
    int n = argc + 7;
    P *b = new (buffer) P[n];
    if (static_cast<void *>(b) != buffer || b[0].id != 5 || b[7].id != 12)
        bad |= 2;
    for (int i = 0; i < n; i++)
        b[i].~P();
    printf("%d\n", bad);
    return bad;
}
