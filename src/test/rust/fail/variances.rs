/* rust-run-needs: core */
/* reference.items.generics: a type uses each of its generics (E0392), and how
   it varies with one that is used is reference.subtyping.variance */
#![feature(rustc_attrs)]
#![allow(dead_code, internal_features)]

struct Never<T>(u8);
enum Lifetime<'a> {
    A(u8),
}
struct Through<'a>(Never<&'a u8>);
struct Itself<T: 'static>(Option<&'static Itself<T>>);
struct Marked<T>(core::marker::PhantomData<T>);

#[rustc_dump_variances]
struct Varies<'a, 'b, T, U, V> {
    a: &'a T,
    b: &'b mut U,
    c: fn(V) -> &'a u8,
}
#[rustc_dump_variances]
struct Object<'a, T>(&'a dyn Fn(T), core::cell::Cell<&'a T>);

fn main() {}
