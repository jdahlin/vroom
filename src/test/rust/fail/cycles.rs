// constants whose values need themselves

trait Counted {
    const N: u32;
    const M: u32 = Self::N;
}

struct G<T>(T);

impl<T> Counted for G<T> {
    const N: u32 = Self::M;
}

const A: u32 = B;
const B: u32 = A;

fn main() {
    println!("{} {}", G::<u8>::N, A);
}
