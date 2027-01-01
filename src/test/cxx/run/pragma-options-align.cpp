/* #1981: "options align=" and "align=" put an entry on #pragma pack's stack. */
#define MEMBERS { char c; int i; double d; short s; }
#pragma options align=packed
struct Packed MEMBERS;
#pragma options align=reset
struct Reset MEMBERS;
#pragma pack(push, 2)
#pragma align=natural
struct Natural MEMBERS;
#pragma pack(pop)
struct Two MEMBERS;
#pragma options align=packed extra
struct Ignored MEMBERS;
#pragma pack(pop)
struct Last MEMBERS;
int main(void)
{
    int natural = __alignof__(double) == 8 ? 24 : 20;
    if (sizeof(struct Packed) != 15)
        return 1;
    if (sizeof(struct Reset) != natural || sizeof(struct Natural) != natural)
        return 2;
    if (sizeof(struct Two) != 16 || sizeof(struct Ignored) != 16)
        return 3;
    return sizeof(struct Last) != natural;
}
