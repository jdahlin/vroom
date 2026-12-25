// Values with a destructor, all or a part of what a constant leaves behind.
struct D(u32);
impl Drop for D {
    fn drop(&mut self) {}
}
struct W {
    d: D,
    n: u32,
}

const FIELD: u32 = W { d: D(1), n: 2 }.n;
const PAIR: (u32, D) = (1, D(3));
const OF_CONSTANT: u32 = PAIR.0;
const COUNT: usize = [D(4), D(5)].len();
const ASSIGNED: D = {
    let mut d = D(6);
    d = D(7);
    d
};
const INSIDE: u32 = {
    let _o = Some(D(9));
    10
};

fn main() {}
