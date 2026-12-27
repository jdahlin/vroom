//% flags -Wall
void f(void) {
	typedef char named[1] __attribute__((unused));
	typedef char plain[1];
}
