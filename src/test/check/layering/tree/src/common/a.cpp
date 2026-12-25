#include "port/file.h"
#include "common/text.h"
#include <host/attributes.h>
#include <host/file.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
/* stderr in a comment, and "stdout" in a string, are no use of them */
const char *name = "stdout";
int length(const char *s) { return snprintf(0, 0, "%s", s); }
void say(const char *s) { fprintf(stderr, "%s", s); }
void say_again(const char *s) { fprintf(stderr, "%s", s); }
