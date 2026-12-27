/* A lifetime that goes from an argument to the result, and is not seen in both:
   mismatched_lifetime_syntaxes. */
#![deny(mismatched_lifetime_syntaxes)]
#![allow(dead_code)]

struct Holds<'a>(&'a u8);

fn hidden_from_elided(a: &u8) -> Holds {
    Holds(a)
}
fn elided_from_hidden(a: Holds) -> &u8 {
    a.0
}
fn elided_from_named<'a>(a: &'a u8) -> &u8 {
    a
}
fn named_from_named<'a>(a: &'a u8) -> Holds<'a> {
    Holds(a)
}
fn shown(a: &u8) -> Holds<'_> {
    Holds(a)
}
fn both_hidden(a: Holds) -> Holds {
    a
}
fn hidden_from_static(a: &'static u8) -> Holds {
    Holds(a)
}
impl Holds<'_> {
    fn of_self(&self) -> Holds {
        Holds(self.0)
    }
    fn not_of_the_other(&self, _b: Holds) -> &u8 {
        self.0
    }
}
trait Gives {
    fn gives(&self) -> Holds;
}

fn main() {}
