/* virtest's entry point; the tool's body is virtest_main (also run in process by vtest's vir suites) */
#include "virtest.h"

int main(int argc, char **argv)
{
    return virtest::run(argc, argv);
}
