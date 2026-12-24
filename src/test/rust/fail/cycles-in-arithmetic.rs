// a cycle that the checked arithmetic of a constant meets first
trait Counted {
    const N: u32;
    const M: u32 = Self::N;
}

struct S;

impl Counted for S {
    const N: u32 = S::M + 1;
}

fn main() {
    println!("{}", S::N);
}
