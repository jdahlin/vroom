/* __builtin_ms_va_start in a System V function (clang's
   err_ms_va_start_used_in_sysv_function); an ms_abi function may */
/* diag-flags: --target=x86_64-linux-gnu */
int f(int n, ...)
{
	__builtin_ms_va_list ap;
	__builtin_ms_va_start(ap, n);
	int x = __builtin_va_arg(ap, int);
	__builtin_ms_va_end(ap);
	return x;
}

__attribute__((ms_abi)) int g(int n, ...)
{
	__builtin_ms_va_list ap;
	__builtin_ms_va_start(ap, n);
	int x = __builtin_va_arg(ap, int);
	__builtin_ms_va_end(ap);
	return x;
}
