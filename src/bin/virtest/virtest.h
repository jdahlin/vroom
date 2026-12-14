#ifndef VCC_BIN_VIRTEST_VIRTEST_H
#define VCC_BIN_VIRTEST_VIRTEST_H

/* virtest's command line, as a function: the arguments after argv[0], the unit printed on standard output, the exit status */
namespace virtest
{
int run(int argc, char **argv);
} // namespace virtest

#endif
