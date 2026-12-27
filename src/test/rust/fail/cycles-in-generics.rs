// a cycle of an instance's constants
trait Counted {
    const N: u32;
    const M: u32 = Self::N;
}

struct G<T>(T);

impl<T> Counted for G<T> {
    const N: u32 = Self::M;
}

fn main() {
    println!("{}", G::<u8>::N);
}
