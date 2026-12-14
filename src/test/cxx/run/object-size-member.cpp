// [ext:clang_builtin_functions] __builtin_object_size of a member array of a
// local object: types 1 and 3 the array, 0 and 2 the bytes to the object's end.
struct Inner { char fixed[3]; int end; char tail[2]; };
struct Outer { int start; Inner in[2]; char end[5]; };

int main()
{
    Outer p;
    if (__builtin_object_size(p.in[1].tail, 1) != 2)
        return 1;
    if (__builtin_object_size(p.in[1].tail, 0) != sizeof(Outer) - 24)
        return 2;
    if (__builtin_object_size(p.in[1].tail, 2) != sizeof(Outer) - 24)
        return 3;
    if (__builtin_object_size(&p.in[0].fixed[1], 1) != 3)
        return 4;
    return 0;
}
