/* #pragma pack counts where a struct's body starts, one inside it for the structs after it (#1867) */
struct A {
    char c;
#pragma pack(1)
    int i;
    long long l;
    char d;
};
struct B {
    char c;
    int i;
};
#pragma pack()
struct C {
#pragma pack(1)
    char c;
    int i;
#pragma pack()
};
#pragma pack(1)
struct D {
    char c;
    int i;
#pragma pack()
    struct E {
        char c;
        int i;
    } e;
};
struct F {
    char c;
    struct G {
        char c;
#pragma pack(2)
        int i;
    } g;
    struct H {
        char c;
        int i;
    } h;
    int i;
};
#pragma pack()

int main(void)
{
    if (sizeof(struct A) != 24 || __builtin_offsetof(struct A, l) != 8)
        return 1;
    if (sizeof(struct B) != 5)
        return 2;
    if (sizeof(struct C) != 8)
        return 3;
    if (sizeof(struct D) != 13 || sizeof(struct E) != 8)
        return 4;
    if (sizeof(struct F) != 24 || sizeof(struct G) != 8 ||
        sizeof(struct H) != 6)
        return 5;
    return 0;
}
