// lengths that are computed, in constants and in a struct

const Z: [u8; 8] = [0; 4 * 2];
static Y: [u8; 3] = [1; 1 + 2];
const L: usize = [0u8; 2 + 1].len();
struct S;
impl S {
    const A: [u8; 4] = [2; 2 * 2];
}
fn lengths() {
    println!("{} {} {} {:?}", Z.len(), Y[2], L, S::A);
}

/* a trait that is not in scope where the struct is has an N too */
mod parts {
    pub trait P {
        const N: usize;
    }
    trait Q {
        const N: usize;
    }
    mod hidden {
        pub trait R {
            const N: usize;
        }
        impl R for super::S {
            const N: usize = 9;
        }
    }
    pub struct S;
    impl P for S {
        const N: usize = 3;
    }
    pub struct L {
        pub a: [u8; S::N],
    }
}
fn field() {
    use parts::{L, P, S};
    let l = L { a: [1; S::N] };
    println!("{}", l.a.len());
}

fn main() {
    lengths();
    field();
}
