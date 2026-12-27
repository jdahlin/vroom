/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* a function's body asks for no more of the lifetimes and type parameters of its
   signature than that says (Rust's RFC 2094) */
#![feature(type_alias_impl_trait)]
#![allow(dead_code, unused_variables, mismatched_lifetime_syntaxes)]
use std::fmt::Debug;

trait Any {}
impl<X> Any for X {}
struct S<'a>(&'a u8);
struct Pair<'a, 'b>(&'a u8, &'b u8);

/* two lifetimes with names, one, or none */
fn both<'a, 'b>(x: &'a u8, y: &'b u8) -> &'a u8 {
    if *x > 1 {
        return y;
    }
    match *y {
        0 => x,
        _ => y,
    }
}
fn one<'a>(x: &'a u8, y: &u8) -> &'a u8 {
    y
}
fn none(x: &u8, all: &mut Vec<&u8>) {
    all.push(x);
}
fn forever(x: &u8) -> &'static u8 {
    x
}
fn wants(x: &'static u8) {}
fn gives(x: &u8) {
    wants(x)
}

/* what is assigned, annotated, or a part */
fn assigned<'a, 'b>(x: &mut &'a u8, y: &'b u8) {
    *x = y;
}
fn annotated<'a, 'b>(y: &'b u8) {
    let z: &'a u8 = y;
}
fn part<'a, 'b>(x: S<'a>, y: S<'b>) -> S<'a> {
    let z = y;
    z
}
fn field(mut x: Pair, y: &u8) {
    x.1 = y;
}

/* what the types of the signature say is so */
fn shorter<'a, 'b>(x: &'a &'b u8, y: &'b u8) -> &'a u8 {
    y
}
fn longer<'a, 'b>(x: &'a &'b u8, y: &'a u8) -> &'b u8 {
    y
}
fn declared<'a, 'b: 'a>(x: &'a u8, y: &'b u8) -> &'a u8 {
    y
}

/* `impl A` and `dyn A` */
fn opaque(x: &u8) -> impl Any {
    x
}
fn object(x: &u8) -> Box<dyn Any> {
    Box::new(x)
}
type Alias<'a> = impl Debug;
#[define_opaque(Alias)]
fn alias<'b>(x: &'b u8) -> Alias<'b> {
    x
}

/* which `self` decides */
struct Own<'a>(&'a u32);
type Other = Own<'static>;
impl<'a> Own<'a> {
    fn whole(self: Own<'a>, x: &u32) -> &u32 {
        x
    }
    fn lent(&self, x: &u32) -> &u32 {
        x
    }
    fn lent_other<'b>(&self, x: &'b u32) -> &'b Own<'a> {
        self
    }
}
impl Other {
    fn aliased(self: &Other, x: &u32) -> &u32 {
        x
    }
}

/* T: 'a */
fn boxed<T: Debug>(x: Box<T>) -> Box<dyn Debug> {
    x
}
fn boxed_for<'a, T: Debug>(x: Box<T>) -> Box<dyn Debug + 'a> {
    x
}
fn boxed_said<'a, T: Debug + 'a>(x: Box<T>) -> Box<dyn Debug + 'a> {
    x
}
fn boxed_implied<'a, T: Debug>(x: &'a T) -> Box<dyn Debug + 'a> {
    Box::new(x)
}
fn projected<'a, I: Iterator>(mut x: I) -> Box<dyn Any + 'a> {
    Box::new(x.next())
}

/* what is written has to be well-formed, though it never runs */
fn asks<T: 'static>() {}
fn turbofish<'a>() {
    asks::<&'a u8>();
}
fn unreached<'a>() {
    return;
    let x: &'static &'a u8;
}

fn pointers<'a>(x: *mut (dyn Any + 'a), y: *mut &'a u8) {
    let ok = y as *mut &'static u8;
    let bad = x as *mut (dyn Any + 'static);
}

fn main() {}
