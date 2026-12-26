/* Where a body may say what an `impl A` is: for its own parameters */
#![feature(type_alias_impl_trait)]
trait Has { type Of; }
type A<T> = impl Sized;
type B<T, U> = impl Sized;
type C<T> = impl Sized;
#[define_opaque(A)]
fn number() -> A<u8> {}
#[define_opaque(A)]
fn right<T>() -> A<T> {}
#[define_opaque(B)]
fn twice<T>() -> B<T, T> {}
#[define_opaque(B)]
fn turned<T, U>() -> B<U, T> {}
#[define_opaque(C)]
fn projected<T: Has>() -> C<T::Of> {}
#[define_opaque(C)]
fn first<T>() -> C<T> {}
fn own<T>(x: T, again: bool) -> impl Sized {
    if again {
        let _: u8 = own(1u8, false);
    }
    x
}
fn main() {}
