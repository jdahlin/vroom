/* linked after relro-read-only.s: the output's .data.rel.ro is writable, and with the other
   RELRO sections (before the code, the link failed: "not contiguous with other relro sections") */
#include <stdio.h>
extern const int table[];
__attribute__((constructor)) static void started(void) { puts("started"); }
struct entry {
  const char *name;
  int (*print)(const char *);
};
extern const struct entry entries[];
const struct entry entries[] = {{"one", puts}, {"two", puts}};
int main(void) {
  for (int i = 0; i < 2; i++) entries[i].print(entries[i].name);
  printf("%d\n", table[0]);
  return 0;
}
