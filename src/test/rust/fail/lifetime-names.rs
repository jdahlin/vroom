/* reference.lifetime-elision, .items.generics: which lifetimes are declared,
   and where one may be left out */
#![allow(dead_code)]

struct One<'a>(&'a u8);
struct Two<'a, 'b>(&'a u8, &'b u8);

/* undeclared */
struct Undeclared(&'a u8);
enum InEnum {
    A(One<'b>),
}
fn parameter(_: &'a u8) {}
fn bound<T: Named<'a>>(_: T) {}
fn body() {
    let x: Option<&'a u8> = None;
    let _ = x;
}
impl One<'c> {}
trait Named<'a> {}

/* declared wrongly */
fn twice<'a, 'a>(_: &'a u8) {}
fn reserved<'static>() {}
impl<'a> Two<'a, 'a> {
    fn hides<'a>(_: &'a u8) {}
}
fn binder<'a>(_: &'a u8, _: for<'a> fn(&'a u8)) {}

/* left out where nothing says which */
struct Missing(&u8);
struct MissingIn(One);
type Alias = &'_ u8;
fn no_parameter() -> &u8 {
    loop {}
}
fn two_parameters(_: &u8, _: &u8) -> Two {
    loop {}
}
fn two_of_them<'a, 'b>(_: &'a u8, _: &'b u8) -> &u8 {
    loop {}
}
fn of_pointer(_: fn() -> &u8) {}
fn in_bound<T: Into<&u8>>(_: T) {}
fn outlives<T: '_>(_: T) {}
impl Named<'_> for One {}
impl Iterator for Two<'_, '_> {
    type Item = &u8;
    fn next(&mut self) -> Option<&u8> {
        None
    }
}

/* how many */
fn too_many(_: One<'static, 'static>) {}
fn too_few<'a>(_: Two<'a>) {}

/* named by the result alone */
fn result_alone(_: for<'a> fn() -> &'a u8) {}
fn of_trait<F: for<'a> Fn() -> &'a u8>(_: F) {}

/* all of these are fine */
static TEXT: &str = "";
const PAIR: Two = Two(&1, &2);
fn elided(x: &u8) -> &u8 {
    x
}
fn in_path(x: One) -> One {
    x
}
fn same<'a>(x: &'a u8, _: &'a u8) -> &'a u8 {
    x
}
impl One<'_> {
    fn of_self(&self, _: &u8) -> &u8 {
        self.0
    }
    fn pointer(_: fn(&u8) -> &u8, _: impl Fn(&u8) -> &u8) {}
}
fn local<'a>(x: &'a u8) {
    fn inner<'a>(x: &'a u8) -> &'a u8 {
        x
    }
    let _: &'a u8 = inner(x);
}

fn main() {}
