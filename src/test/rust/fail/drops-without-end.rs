// what is dropped is of ever larger types, though each has a size
use core::marker::PhantomData;

struct Holds<T> {
    of: T,
    next: PhantomData<Holds<(T,)>>,
}

/* (the same type again, or one of a few) */
struct List<T> {
    of: T,
    next: PhantomData<List<T>>,
    other: PhantomData<List<u8>>,
}

fn take(x: Holds<u32>) {}

fn main() {
    let y: Option<Holds<u8>> = None;
    let fine: Option<List<u16>> = None;
}
