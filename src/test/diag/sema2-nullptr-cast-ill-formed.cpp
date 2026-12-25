/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [expr.static.cast], [expr.reinterpret.cast]/4: std::nullptr_t converts to no floating-point type */
double s = static_cast<double>(nullptr);
double c = (double)nullptr;
double r = reinterpret_cast<double>(nullptr);
float f = float(nullptr);
bool b = static_cast<bool>(nullptr);
unsigned long l = reinterpret_cast<unsigned long>(nullptr);
