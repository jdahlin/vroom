// what `cfg` leaves out of a tuple or an array
macro_rules! list {
    ($($e:expr),*) => {
        [$($e),*]
    };
}
#[rustfmt::skip]
fn main() {
    println!("{:?} {:?}", (#[cfg(any())] 1, 2), (2, #[cfg(any())] 1));
    println!("{:?} {:?}", (#[cfg(any())] 1, 2,), (2, #[cfg(any())] 1,));
    println!("{:?} {:?}", (#[cfg(any())] 1,), (#[cfg(all())] 1,));
    let t = (#[cfg(any())] 1, 2);
    println!("{}", t.0);
    println!("{:?}", list!(#[cfg(any())] 1, 2, #[cfg(all())] 3, #[cfg(any())] 4));
    let mut last = ' ';
    for c in '\u{D7FE}'.. {
        last = c;
        if c > '\u{E001}' {
            break;
        }
    }
    println!("{:x}", last as u32);
}
