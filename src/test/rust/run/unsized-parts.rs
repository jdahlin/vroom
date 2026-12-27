/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* Unsize as a bound, on which ThinBox stands, structs that end in what loses
   its size, and memory that a constant allocates. */
#![feature(unsize, thin_box, core_intrinsics, const_heap)]
#![allow(internal_features)]

use std::boxed::ThinBox;
use std::fmt::{Debug, Display};
use std::intrinsics::{const_allocate, const_deallocate, const_make_global};
use std::marker::Unsize;

struct Ends<A, T: ?Sized> {
    first: A,
    last: T,
}

trait Named: Debug {
    type Name: Display;
    fn name(&self) -> Self::Name;
}

#[derive(Debug)]
struct One(u8);

impl Named for One {
    type Name = &'static str;
    fn name(&self) -> &'static str {
        "one"
    }
}

fn boxed<T: Unsize<U>, U: ?Sized>(value: T) -> ThinBox<U> {
    ThinBox::new_unsize(value)
}

fn seen<T: Unsize<U>, U: ?Sized>(value: &T) -> &U {
    value
}

struct Loud(&'static str);

impl Drop for Loud {
    fn drop(&mut self) {
        println!("dropped {}", self.0);
    }
}

trait Any {}
impl<T> Any for T {}

/* a list of two, each with the next one's address */
struct Link {
    value: u32,
    next: Option<&'static Link>,
}

const LINKS: &Link = unsafe {
    let second = const_allocate(size_of::<Link>(), align_of::<Link>()).cast::<Link>();
    second.write(Link { value: 2, next: None });
    let second = &*const_make_global(second.cast()).cast::<Link>();
    let first = const_allocate(size_of::<Link>(), align_of::<Link>()).cast::<Link>();
    first.write(Link { value: 1, next: Some(second) });
    let gone = const_allocate(16, 8);
    const_deallocate(gone, 16, 8);
    &*const_make_global(first.cast()).cast::<Link>()
};

fn main() {
    let a: ThinBox<[u16]> = boxed([1u16, 2, 3]);
    println!("{a:?} {}", size_of_val(&a));
    let b: ThinBox<dyn Named<Name = &'static str>> = boxed(One(7));
    println!("{b:?} {}", b.name());
    let c: ThinBox<dyn Any> = boxed(Loud("c"));
    drop(c);
    let none: ThinBox<dyn Debug> = boxed(());
    println!("{none:?}");
    println!("{:?}", seen::<_, [u8]>(&[4, 5]));
    println!("{:?}", seen::<_, dyn Debug + Send>(&"text"));
    let whole = Ends { first: 9u8, last: [1u32, 2] };
    let part: &Ends<u8, [u32]> = seen(&whole);
    println!("{} {:?}", part.first, &part.last);
    let up: &Ends<u8, dyn Debug> = &whole;
    println!("{} {:?}", up.first, &up.last);
    println!("{} {}", LINKS.value, LINKS.next.unwrap().value);
}
