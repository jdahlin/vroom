// [conv.fctptr]/1 + [dcl.constinit]: constexpr function pointer with noexcept
// dropped, used to initialize a constinit function pointer variable.

void handler() noexcept {}

using Handler = void (*)();
static constexpr Handler kDefault = handler;
constinit Handler g_handler = kDefault;

int main() { return g_handler == &handler ? 0 : 1; }
