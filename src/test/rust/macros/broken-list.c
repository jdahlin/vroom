/* a program that greets as one of procedural macros does, and lists what is of
   no macro first (src/frontend/rust/macro-server.cpp) */
#include <unistd.h>

int main(void)
{
    char begins[8];
    static const char answer[] = "macros-1\6\0\0\0hhelp";
    if (read(0, begins, sizeof begins) != sizeof begins)
        return 1;
    return write(1, answer, sizeof answer) != sizeof answer;
}
