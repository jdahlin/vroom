/* cxx-run-requires: cpu=x86_64, os!=windows */
// [ext:gnu_asm_statements]: x86's "Ws" constraint and "i" of an address
// constant, printed through %p (protobuf's StrongPointer: a relocation with no
// instruction)
int target_variable = 5;

int target_function()
{
    return 7;
}

template <typename T, T pointer>
inline __attribute__((always_inline)) void strong()
{
    asm(".reloc ., BFD_RELOC_NONE, %p0" ::"Ws"(pointer));
}

int main()
{
    strong<int *, &target_variable>();
    strong<int (*)(), &target_function>();
    asm volatile("# %p0 %p1" ::"i"(&target_variable), "Ws"(&target_function));
    return target_variable + target_function() == 12 ? 0 : 1;
}
