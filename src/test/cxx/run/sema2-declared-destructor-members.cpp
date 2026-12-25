/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-declared-destructor-members-2.cpp */
#include "units/sema2-declared-destructor-members.h"
TZ *make(int *count);
int main() {
  int count = 0;
  TZ *z = make(&count);
  Destroy<TZ>::at(z);
  return count == 7 ? 0 : 1;
}
