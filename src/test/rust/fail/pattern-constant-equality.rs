/* reference.patterns.const.structural-equality: a constant is a pattern if its
   type's `==` is derived, and there is one */
struct None1(u8);
struct Written(u8);
impl PartialEq for Written {
    fn eq(&self, _: &Written) -> bool {
        true
    }
}
#[derive(PartialEq)]
enum E<T> {
    A(T),
    B,
}
#[derive(PartialEq)]
struct Holds(Written);
#[derive(PartialEq)]
struct Derived(u8);

const NONE: None1 = None1(1);
const WRITTEN: Written = Written(1);
const ARGUMENT: E<None1> = E::B;
const HOLDS: &[Holds] = &[Holds(Written(1))];
const DERIVED: E<Derived> = E::A(Derived(1));
const NAN: f64 = f64::NAN;
const PAIR: (f32, u8) = (f32::NAN, 1);

fn main() {
    match None1(1) { NONE => {} _ => {} }
    match Written(1) { WRITTEN => {} _ => {} }
    match E::A(None1(1)) { ARGUMENT => {} _ => {} }
    match &[Holds(Written(1))][..] { HOLDS => {} _ => {} }
    match E::A(Derived(1)) { DERIVED => {} _ => {} }
    match 1.0 { NAN => {} _ => {} }
    match 1.0 { f64::NAN => {} _ => {} }
    match (1.0, 1) { PAIR => {} _ => {} }
}
