/* two versions of `answer` ([ext:gnu] .symver), as libomp's KMP_VERSION_SYMBOL */
int new_answer(void) { return 42; }
int old_answer(void) { return 41; }
__asm__(".symver new_answer, answer@@V2");
__asm__(".symver old_answer, answer@V1");
