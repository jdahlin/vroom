// [temp.explicit]/10 [impl.clang]: an explicit instantiation definition of a class template in an anonymous
// namespace makes local functions, as any other use does: a member whose structors are inline (a nested class's
// constructor and destructor) and a constructor defined outside the class are defined, not left undefined.
// Returns 0 when they run.
namespace {

template <class C, int mode>
class Parser final {
 public:
  static int Run(const C* text, int length) {
    Parser<C, mode> parser(text, length);
    return parser.Parse();
  }

 private:
  Parser(const C* text, int length);

  class Scope final {
   public:
    explicit Scope(Parser<C, mode>* parser) : parser_(parser) { parser_->forced_ = true; }
    ~Scope() { parser_->forced_ = false; }

   private:
    Parser<C, mode>* const parser_;
  };

  int Parse() {
    Scope scope(this);
    return forced_ && length_ == 3 && text_[0] == 7 ? 0 : 1;
  }

  const C* text_;
  int length_;
  bool forced_ = false;
};

template <class C, int mode>
Parser<C, mode>::Parser(const C* text, int length) : text_(text), length_(length) {}

template class Parser<unsigned char, 0>;
template class Parser<unsigned char, 1>;
template class Parser<unsigned short, 0>;

}  // namespace

int main() {
  const unsigned char bytes[3] = {7, 8, 9};
  const unsigned short wide[3] = {7, 8, 9};
  return Parser<unsigned char, 0>::Run(bytes, 3) + Parser<unsigned short, 0>::Run(wide, 3);
}
