/*
 * The test list (src/cmake/test-list.cmake writes it to vtest-tests.list beside the tools): every test of the tree,
 * the suites and the plain programs alike, with CTest's properties.  `vtest --tests` selects and runs them in
 * place of ctest: presets of labels, -L/-LE/-R/-E, fixtures, resource locks, processors per test, timeouts.
 */
#ifndef VTEST_TEST_LIST_H
#define VTEST_TEST_LIST_H

namespace vtest_suite
{

/* vtest --tests [--preset NAME] [-L RE] [-LE RE] [-R RE] [-E RE] [-j N] [-N] [-V] [--list FILE] [--out DIR] */
int test_list_main(int argc, char **argv);

} // namespace vtest_suite

#endif
