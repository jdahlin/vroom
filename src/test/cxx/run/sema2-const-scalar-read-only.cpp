/* [dcl.type.cv]/4: "Any attempt to modify a const object ... during its
   lifetime results in undefined behavior": const scalars are in the
   read-only section, which every linker puts before the writable data (in
   the same section they would follow `writable`) */
int writable = 1;
extern const int number;
const int number = 5;
extern const double real;
const double real = 0.5;
extern int *const pointer;
int *const pointer = &writable;
extern const volatile char letter;
const volatile char letter = 'a';

static bool before(const volatile void *a, const volatile void *b)
{
    return reinterpret_cast<unsigned long long>(a) <
           reinterpret_cast<unsigned long long>(b);
}

int main()
{
    if (!before(&number, &writable) || !before(&real, &writable) ||
        !before(&letter, &writable))
        return 1;
    return *pointer + number + (letter == 'a') + (real == 0.5) != 8;
}
