class SD {
 protected:
  enum Bytecode : unsigned char { kA = 1, kB };
};
struct By : public SD {
  using SD::Bytecode;
  using enum Bytecode;
};
int main() { return By::kB - 2 + By::kA - 1; }
