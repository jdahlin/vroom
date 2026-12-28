/* rust-run-edition: 2024 */
/* what a type is, is said by something behind it or by what is asked of it */
use std::fmt::Debug;
use std::mem::size_of;

fn size<T>(_: &T) -> usize {
    size_of::<T>()
}

/* the arrays' and tuples' parts are numbers so far: the bound says which */
fn same<T: PartialEq<U> + Debug, U: Debug>(a: T, b: U) {
    println!("{:?} {:?} {}", a, b, a == b);
}
fn is_bytes<T: PartialEq<[u8; 3]> + Copy>(of: T) {
    println!("{}", size(&of));
}
fn is_pair<T: PartialEq<(u8, u16)>>(of: T) {
    println!("{}", size(&of));
}
fn hidden() -> impl PartialEq<[u8; 2]> + Debug {
    [4; 2]
}

/* the last arm's pattern says what the first one's guard asks */
struct Known(i32);
impl Known {
    fn is_big(&self) -> bool {
        self.0 > 4
    }
}
trait Made {
    fn made() -> Self;
}
impl Made for Known {
    fn made() -> Self {
        Known(5)
    }
}
fn make<T: Made>() -> T {
    T::made()
}

/* a value that is repeated is copied: one impl says which this is */
#[derive(Clone, Default, Debug)]
struct Sometimes<T>(T);
impl Copy for Sometimes<u8> {}

/* the type without generics around an inner function */
struct Single(usize);
impl Single {
    fn inner() -> Single {
        fn made() -> Single {
            Self(8)
        }
        made()
    }
}

/* a foreign static that is said to be safe */
#[unsafe(no_mangle)]
static OWN_NUMBER: i32 = 6;
mod foreign {
    unsafe extern "C" {
        #[link_name = "OWN_NUMBER"]
        pub safe static NUMBER: i32;
    }
}

fn main() {
    is_bytes([1; 3]);
    is_bytes([1, 2, 3]);
    is_pair((1, 2));
    println!("{:?}", hidden());
    same([1, 2], [1u8, 2]);
    match make() {
        x if x.is_big() => println!("big {}", x.0),
        Known(n) => println!("{}", n),
    }
    println!("{}", size(&[Sometimes::default(); 13]));
    println!("{}", Single::inner().0);
    println!("{}", foreign::NUMBER);
}
