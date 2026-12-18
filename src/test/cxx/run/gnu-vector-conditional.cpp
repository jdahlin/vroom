// [ext:gnu_vector_size] c ? a : b with a vector condition selects lane by lane
typedef unsigned char V __attribute__((vector_size(16)));
int main()
{
    V a = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    V b = {16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1};
    V m = a >= b ? a : b;
    for (int i = 0; i < 16; i++) {
        unsigned char want = a[i] >= b[i] ? a[i] : b[i];
        if (m[i] != want)
            return 1;
    }
    return 0;
}
