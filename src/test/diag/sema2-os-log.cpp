/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_builtin_functions] calls of the os_log() format builtins that are
   errors, and one that is not */
struct N { ~N(); };
void f(char *buf, N n, const char *s) {
  __builtin_os_log_format(buf, "%s", n);
  void *p = __builtin_os_log_format(buf, "%d", 3);
  __SIZE_TYPE__ k = __builtin_os_log_format_buffer_size("%d", 3);
  int q = __builtin_os_log_format(buf, "%d", 3);
  __builtin_os_log_format(buf);
  __builtin_os_log_format();
  __builtin_os_log_format(buf, s, 3);
  __builtin_os_log_format(buf, "%d");
  __builtin_os_log_format(3, "%d", 1.0);
  __builtin_os_log_format(buf, "%{public}s %{private, mask.xyz}d %P %m", "a", 3, 4, s);
  __builtin_os_log_format(buf, L"x");
  __builtin_os_log_format_buffer_size(3);
  static_assert(__builtin_os_log_format_buffer_size("%d", 3) == 8);
  constexpr int zz = __builtin_os_log_format_buffer_size("%s %d", s, 3);
}
