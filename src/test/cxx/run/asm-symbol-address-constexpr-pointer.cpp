// x86's "Ws" with a constexpr pointer variable (protobuf's StrongPointer, there static):
// `.reloc ., BFD_RELOC_NONE, sym` makes the symbol referenced, no instruction runs
/* cxx-run-requires: cpu=x86_64, os!=windows */
struct Traits {
    template <class T> struct Value {
        static constexpr const int *StrongPointer() { return &T::x; }
    };
};
struct Message {
    static const int x;
};
const int Message::x = 7;
template <class T> __attribute__((always_inline)) void strong_reference()
{
    constexpr auto ptr = Traits::Value<T>::StrongPointer();
    asm(".reloc ., BFD_RELOC_NONE, %p0" ::"Ws"(ptr));
}
int main()
{
    strong_reference<Message>();
    return Message::x == 7 ? 0 : 1;
}
