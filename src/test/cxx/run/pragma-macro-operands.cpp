/* cxx-run-flags: -std=c++20 */
/* the operands of #pragma pack and weak are macro-expanded, in a _Pragma too */
extern "C" int printf(const char *, ...);
#define ALIGNMENT 2
#define PUSH push
#define ALL (push, 1)
#pragma pack(PUSH, ALIGNMENT)
struct pushed {
    char c;
    int i;
};
#pragma pack(pop)
struct natural {
    char c;
    int i;
};
_Pragma("pack(push, ALIGNMENT)") struct operated {
    char c;
    int i;
};
_Pragma("pack(pop)")
#pragma pack ALL
struct whole {
    char c;
    int i;
};
#pragma pack(pop)
#define NAME(x) missing_##x
#pragma weak NAME(function)
extern "C" int missing_function();
int main()
{
    printf("%d %d %d %d\n", (int)sizeof(struct pushed), (int)sizeof(struct natural), (int)sizeof(struct operated),
           (int)sizeof(struct whole));
    printf("%s\n", &missing_function != 0 ? "defined" : "undefined");
    return 0;
}
