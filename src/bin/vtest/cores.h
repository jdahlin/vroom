#ifndef VTEST_CORES_H
#define VTEST_CORES_H
/*
 * The cores that the tests of one `vtest --tests` run share.
 *
 * The runner makes a directory with one file per core (`-j`), and who runs something holds the lock of one: the runner
 * for a test that is one program, and a suite, which is given the directory with `--cores DIR`, for each of its cases.  So
 * a suite is as wide as the cores that are free, and a suite's last long case leaves the other cores to the next suite.
 * The kernel gives a lock back when its process ends, however it ends.
 */
namespace vtest_suite
{

/* `--cores DIR`; without it every take succeeds at once, and -j alone is the limit */
void cores_use(const char *directory);
/* DIR, to hand on to a part of vtest started by vtest; null: none */
const char *cores_directory();

/* makes DIR with the files of `count` cores */
bool cores_make(const char *directory, int count);

/* a core that is held; trivial, for a vector of them: who took it gives it back */
struct Core {
    int file = -1;
};
/* takes a core if one is free */
bool core_try_take(Core *core);
/* waits for one */
void core_take(Core *core);
void core_release(Core *core);

/* a case's core: the thread's own when it holds one already (a case that runs cases) */
class CaseCore
{
  public:
    CaseCore();
    CaseCore(const CaseCore &) = delete;
    CaseCore &operator=(const CaseCore &) = delete;
    ~CaseCore();

  private:
    Core core_;
    bool is_outermost_;
};

/* waits for the lock of the file PATH, which it makes, and holds it until this process ends */
void lock_until_exit(const char *path);

} // namespace vtest_suite
#endif
