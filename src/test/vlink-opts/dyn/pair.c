/* the reference comes before the definition, and the member it extracts (ar_pair1.c) refers to that definition,
   which another member (ar_pair2.c) has too: the object's is taken first */
int pair_first(void);
__asm__(".globl pair_first");
int pair_second(void) { return 1; }
int uses_pair(void) { return pair_first(); }
