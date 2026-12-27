/* What defines a type alias's `impl A` does it for lifetimes that are its own */
#![feature(type_alias_impl_trait)]
type A<'a> = impl Sized + 'a;
type B<'a> = impl Sized + 'a;
type C<'a> = impl Sized + 'a;
type D<'a> = impl Sized + 'a;
type E<'a> = impl Sized + 'a;

fn same(x: &str) -> &str {
    x
}

#[define_opaque(A)]
fn good<'a>(x: &'a str) -> A<'a> {
    x
}
#[define_opaque(B)]
fn pointer() -> for<'a> fn(&'a str) -> B<'a> {
    same
}
#[define_opaque(C)]
fn elided(f: fn(u8)) -> fn(C<'_>) {
    f
}
#[define_opaque(D)]
fn called() -> impl Fn(&str) -> D<'_> {
    same
}
#[define_opaque(E)]
fn fixed(x: &'static str) -> E<'static> {
    x
}

fn main() {}
