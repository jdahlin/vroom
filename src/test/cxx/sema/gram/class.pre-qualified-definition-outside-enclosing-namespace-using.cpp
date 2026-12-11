// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.pre]/3 (CWG417): a qualified class definition shall appear in a
// namespace enclosing the nominated one, whatever its lookup finds there
// (a class a using-declaration brings in too).
namespace cwg417 {
  namespace N {
    struct H;
  }
  using N::H;
  struct G;
  namespace M {
    struct cwg417::G {}; // expected-error {{cannot define or redeclare 'G' here because namespace 'M' does not enclose namespace 'cwg417'}}
    struct cwg417::H {}; // expected-error {{cannot define or redeclare 'H' here because namespace 'M' does not enclose namespace 'cwg417'}}
  }
}
