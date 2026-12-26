/* .init_array and .fini_array named by an attribute have the arrays' types, and stay with the RELRO sections when an
   assembler's is PROGBITS; a section that is executable and writable is behind the code, before them (as lld) */
#include <stdio.h>
extern const char patched_code[];
static void first(void) { puts("array"); }
static void last(void) { puts("end"); }
__attribute__((section(".init_array"), used)) static void (*const starts)(void) = first;
__attribute__((section(".fini_array"), used)) static void (*ends)(void) = last;
int main(void)
{
  printf("%d\n", (const char *)main < patched_code && patched_code < (const char *)&starts);
  return 0;
}
