// Impls of one trait that differ in a later argument, in a constant's value or
// in how many parts a tuple has

trait Field<Of, How, const VARIANT: i32, const FIELD: u32> {
    fn index(&self) -> usize;
}

struct Safe;
struct Raw;

const fn id(name: &str) -> u32 {
    let bytes = name.as_bytes();
    let mut hash = 7u32;
    let mut i = 0;
    while i < bytes.len() {
        hash = hash * 31 + bytes[i] as u32;
        i += 1;
    }
    hash
}

macro_rules! fields {
    (@one ($($all:ident)*) $index:tt) => {
        impl<X, $($all),*> Field<(), (X, Safe), { -1 }, { id(stringify!($index)) }>
            for ($($all,)*)
        {
            fn index(&self) -> usize {
                $index
            }
        }
        impl<X, $($all),*> Field<(), (X, Raw), { -1 }, { id(stringify!($index)) }>
            for ($($all,)*)
        {
            fn index(&self) -> usize {
                10 + $index
            }
        }
    };
    ($all:tt $($index:tt)*) => {
        $(fields!(@one $all $index);)*
    };
}
fields!((A) 0);
fields!((A B) 0 1);
fields!((A B C) 0 1 2);

// (a value that is not known yet, and one that is another constant)
trait Counted {
    const N: usize;
}
impl Counted for u8 {
    const N: usize = 2;
}
trait Sized2<const N: usize> {
    fn size(&self) -> usize {
        N
    }
}
impl Sized2<2> for u8 {}
impl Sized2<3> for u16 {}

fn size_of_it<const N: usize>(it: impl Sized2<N>) -> usize {
    it.size()
}

fn main() {
    let two = (1u8, 2u16);
    assert_eq!(Field::<(), (u8, Safe), -1, { id("1") }>::index(&two), 1);
    assert_eq!(Field::<(), (u8, Raw), -1, { id("0") }>::index(&two), 10);
    let three = (1u8, 2u16, 3u32);
    assert_eq!(Field::<(), ((), Raw), -1, { id("2") }>::index(&three), 12);
    assert_eq!(size_of_it(1u8), 2);
    assert_eq!(size_of_it(1u16), 3);
    assert_eq!(<u8 as Sized2<{ <u8 as Counted>::N }>>::size(&1), 2);
}
