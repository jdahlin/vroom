// Protobuf src/google/protobuf/port.h:87 (option_interpreter.cc): inline asm
// "Ws" operand referencing a static constexpr variable initialized to a
// function address.
// EXPECT: pass
void target() {}

void strong_ref()
{
    static constexpr auto ptr = &target;
    asm(".reloc ., BFD_RELOC_NONE, %p0" ::"Ws"(ptr));
}

int main()
{
    strong_ref();
    return 0;
}
