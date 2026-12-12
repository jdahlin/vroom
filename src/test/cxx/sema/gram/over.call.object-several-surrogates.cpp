// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.call.object]/2, [over.match.viable]/3: of several surrogate call
// functions, those an argument does not convert for are not viable; the
// conversion function of the one chosen is checked for access.
struct Public {};
struct Private {};
class A {
public:
  typedef void (*PublicSurrogate)(Public &);
  operator PublicSurrogate() const;
private:
  typedef void (*PrivateSurrogate)(Private &);
  operator PrivateSurrogate() const; // expected-note {{declared private here}}
};
void test(const A &ca, Public &pub, Private &priv) {
  ca(pub);
  ca(priv); // expected-error {{'operator void (*)(Private &)' is a private member of 'A'}}
}
