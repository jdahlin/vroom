/* #pragma pack: any integer literal is the packing; a pragma that is malformed, or that a token follows, is ignored
   whole, push and pop included (clang's sizes) */
int printf(const char *, ...);
#pragma pack(4)
#pragma pack(1) junk
struct junk_after { char c; long long i; };
#pragma pack(push, "label", 1)
struct string_label { char c; long long i; };
#pragma pack(1u)
struct suffix { char c; long long i; };
#pragma pack(0x2UL) /* a comment */
struct hexadecimal { char c; long long i; };
#pragma pack(/* in */ 4 /* and after */)
struct comments { char c; long long i; };
#pragma pack(push, 3)
struct not_a_power { char c; long long i; };
#pragma pack(push, label, 1)
#pragma pack(push, 2)
#pragma pack(pop, 3)
struct pop_ignored { char c; long long i; };
#pragma pack(pop, other, 8)
struct other_label { char c; long long i; };
#pragma pack(pop, label)
struct popped { char c; long long i; };
#pragma pack
struct bare { char c; long long i; };
#pragma pack()
struct reset { char c; long long i; };
int main(void)
{
    printf("%d %d %d %d %d\n", (int)sizeof(struct junk_after), (int)sizeof(struct string_label),
           (int)sizeof(struct suffix), (int)sizeof(struct hexadecimal), (int)sizeof(struct comments));
    printf("%d %d %d %d %d %d\n", (int)sizeof(struct not_a_power), (int)sizeof(struct pop_ignored),
           (int)sizeof(struct other_label), (int)sizeof(struct popped), (int)sizeof(struct bare),
           (int)sizeof(struct reset));
    return 0;
}
