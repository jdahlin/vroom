// Protobuf src/google/protobuf/port.cc:66: class template argument deduction
// from a function argument (absl::Cleanup(PrintAllCounters)).
// EXPECT: pass
template <typename Callback>
struct Cleanup {
    Callback cb;
    explicit Cleanup(Callback c) : cb(c) {}
    ~Cleanup() { cb(); }
};

template <typename Callback>
Cleanup(Callback) -> Cleanup<Callback>;

static void PrintAllCounters() {}

int main()
{
    auto print = Cleanup(PrintAllCounters);
    (void)print;
    return 0;
}
