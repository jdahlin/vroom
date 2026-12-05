// [stmt.label], [implimits]: a run of 2000 case labels on one statement
// (clang's generated arm_sme_streaming_attrs.inc has about a thousand)
// nests in the grammar only, not beyond the parser's nesting limit.
#define C1(n) case n:
#define C10(n)                                                                 \
    C1(n##0) C1(n##1) C1(n##2) C1(n##3) C1(n##4) C1(n##5) C1(n##6) C1(n##7)     \
        C1(n##8) C1(n##9)
#define C100(n)                                                                \
    C10(n##0) C10(n##1) C10(n##2) C10(n##3) C10(n##4) C10(n##5) C10(n##6)      \
        C10(n##7) C10(n##8) C10(n##9)
#define C1000(n)                                                               \
    C100(n##0) C100(n##1) C100(n##2) C100(n##3) C100(n##4) C100(n##5)          \
        C100(n##6) C100(n##7) C100(n##8) C100(n##9)
int classify(int x)
{
    switch (x) {
        C1000(1)
        C1000(2)
        return 1;
    default:
        return 0;
    }
}
int main()
{
    if (classify(1000) != 1 || classify(2999) != 1 || classify(1500) != 1)
        return 1;
    if (classify(999) != 0 || classify(3000) != 0)
        return 2;
    return 0;
}
