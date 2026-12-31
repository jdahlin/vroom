//% test run
//% requires arch=aarch64 os=linux
/* memory tags on memory that has them; a processor without them prints the same */
#include <arm_acle.h>

/* (a cross build has no headers of the system's) */
int printf(const char *, ...);
unsigned long getauxval(unsigned long);
int prctl(int, ...);
void *mmap(void *, unsigned long, int, int, int, long);

#define TAG(p) ((unsigned)((unsigned long)(p) >> 56 & 15))

static int tags(void)
{
    /* PR_SET_TAGGED_ADDR_CTRL: tagged addresses, and all 16 tags to choose from (Linux starts with none) */
    if (prctl(55, 1UL | 0xffffUL << 3, 0UL, 0UL, 0UL))
        return 7;
    /* PROT_READ | PROT_WRITE | PROT_MTE, MAP_PRIVATE | MAP_ANONYMOUS */
    char *p = mmap(0, 4096, 0x23, 0x22, -1, 0);
    if (p == (void *)-1)
        return 1;
    char *three = __arm_mte_increment_tag(p, 3);
    if (TAG(three) != 3 || __arm_mte_exclude_tag(three, 1) != 9)
        return 2;
    __arm_mte_set_tag(three);
    if (__arm_mte_get_tag(p) != three || TAG(__arm_mte_get_tag(p + 16)))
        return 3;
    /* every tag but 5 is excluded */
    char *five = __arm_mte_create_random_tag(p, 0xffff & ~(1 << 5));
    if (TAG(five) != 5)
        return 4;
    if (__arm_mte_ptrdiff(five + 48, three) != 48 ||
        __arm_mte_ptrdiff(three, five + 48) != -48)
        return 5;
    int array[4];
    int *first = __arm_mte_increment_tag(array, 1);
    return __arm_mte_ptrdiff(first, array) ? 6 : 0;
}

int main(void)
{
    const int has_tags = getauxval(26 /* AT_HWCAP2 */) >> 18 & 1;
    printf("%d\n", has_tags ? tags() : 0);
    return 0;
}
