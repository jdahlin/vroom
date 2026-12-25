/* rust-run-needs: std */
// [x; n] whose count is of a type parameter: it is another for each

struct Row<T>(T);

impl<T> Row<T> {
    const WIDTH: usize = 4;
    fn width() -> usize {
        let row = [1u8; Self::WIDTH];
        row.len()
    }
}

fn pointers<T>() -> usize {
    let a = [0u16; std::mem::size_of::<*mut T>()];
    a.len() + std::mem::size_of_val(&a)
}

const fn eight<T>() -> usize {
    if false { std::mem::size_of::<T>() } else { 8 }
}

fn sum<T>() -> u32 {
    let a = [3u32; eight::<T>()];
    a.iter().sum()
}

// `///` in a matcher matches nothing
macro_rules! none {
    (
        /// nothing
    ) => {
        5
    };
}

fn main() {
    println!("{} {}", Row::<u8>::width(), Row::<String>::width());
    println!("{} {}", pointers::<u64>(), sum::<u8>());
    println!("{}", none!());
}
