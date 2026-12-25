/* cxx-run-flags: -fsema2 */
// [except.spec]/3, [impl.clang]: a C library function the compiler knows may
// be declared again without its exception specification.
extern "C" double sin(double)throw(); extern "C" double sin(double);
extern "C" unsigned long strlen(const char*)noexcept; extern "C" unsigned long strlen(const char*);
int main(){return strlen("abc")!=3;}
