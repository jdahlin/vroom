/* macOS has exp10 as ___exp10 alone: clang's builtins call that, and a
 * function the program declares as exp10 keeps its name.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=gnu23
 * MATCH: _power: \tbl\t___exp10\n
 * MATCH: _powerf: \tbl\t___exp10f\n
 * MATCH: _lanes: \tbl\t___exp10f\n
 * MATCH: _declared: \tbl\t_exp10\n
 */
typedef float Lanes __attribute__((vector_size(16)));
double exp10(double);

double power(double x)
{
	return __builtin_exp10(x);
}

float powerf(float x)
{
	return __builtin_exp10f(x);
}

Lanes lanes(Lanes x)
{
	return __builtin_elementwise_exp10(x);
}

double declared(double x)
{
	return exp10(x);
}
