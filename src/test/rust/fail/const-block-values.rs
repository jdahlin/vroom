// const { } whose value cannot be made: known only for the arguments of a
// function, and used or not.
fn large<T>() {
    const { assert!(std::mem::size_of::<T>() > 1) }
}

fn index() -> i32 {
    const {
        let mut i = 0;
        while i < 5 {
            i += 1;
        }
        [1, 2][i]
    }
}

fn main() {
    large::<u16>();
    large::<u8>();
    index();
    if index() == 0 {
        const { 1 / (std::mem::size_of::<u8>() - 1) };
    }
}
