#include "local.h"
#include <a.h>
#include <a.h>
#include <b.h>
#include <s.h>
#if __has_include(<has.h>) && !__has_include(<absent.h>)
#endif
#if __has_embed("../inc/asked.bin")
#endif
const char data[] = {
#embed "../inc/data.bin"
};
const char *name = __FILE__;
int main() { return a() + b() + s() + f() + local() + data[0]; }
