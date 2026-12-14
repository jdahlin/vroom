/* [ext:gnu_attributes] aligned below the type's own on a scalar's typedef:
   gcc's <xmmintrin.h> __x86_float_u, which its unaligned loads read through */
typedef float unaligned_float __attribute__((__may_alias__, __aligned__(1)));
typedef int unaligned_int __attribute__((__aligned__(1)));

int main()
{
    alignas(4) unsigned char bytes[8] = {0, 0, 0x80, 0x3f, 5, 0, 0, 0};
    float f = *reinterpret_cast<const unaligned_float *>(bytes);
    int i = *reinterpret_cast<const unaligned_int *>(bytes + 4);
    if (f != 1.0f || i != 5)
        return 1;
    return 0;
}
