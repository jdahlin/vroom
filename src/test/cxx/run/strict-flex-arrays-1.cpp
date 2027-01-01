//% flags -fstrict-flex-arrays=1
// #2251: which last arrays may have more elements than declared.
struct Four { int n; int data[4]; };
struct One { int n; int data[1]; };
struct Zero { int n; int data[0]; };
struct Flexible { int n; int data[]; };

constexpr unsigned long unknown = static_cast<unsigned long>(-1);
constexpr int level = 1;

template <typename T> __attribute__((noinline)) unsigned long left(T *p)
{
    return __builtin_object_size(p->data, 1);
}

int main()
{
    static int room[16];
    void *at = room;
    return !(left(static_cast<Four *>(at)) == 16 &&
             left(static_cast<One *>(at)) == (level > 1 ? 4 : unknown) &&
             left(static_cast<Zero *>(at)) == (level > 2 ? 0 : unknown) &&
             left(static_cast<Flexible *>(at)) == unknown);
}
