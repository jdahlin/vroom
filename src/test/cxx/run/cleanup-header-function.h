/* a header's inline function, used only by a cleanup attribute */
#ifndef CLEANUP_HEADER_FUNCTION_H
#define CLEANUP_HEADER_FUNCTION_H
extern int cleaned;
static inline void count_cleanup(int *p) { cleaned += *p; }
inline void count_cleanup_inline(int *p) { cleaned += 10 * *p; }
static inline void count_cleanup_in_template(int *p) { cleaned += 100 * *p; }
#endif
