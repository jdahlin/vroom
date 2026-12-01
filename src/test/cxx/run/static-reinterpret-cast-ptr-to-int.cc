// Constant pointer-to-integer reinterpret_cast in static variable initializer
// (e.g. function address table `reinterpret_cast<unsigned long>(&fn)`).

int target() { return 42; }

struct Entry {
    unsigned long addr;
};

static const Entry kTable[] = {{reinterpret_cast<unsigned long>(&target)}};

int main()
{
    auto fn = reinterpret_cast<int (*)()>(kTable[0].addr);
    return fn() == 42 ? 0 : 1;
}
