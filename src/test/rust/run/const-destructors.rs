// values with a destructor that a constant makes and moves, and does not drop
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
struct W {
    d: D,
    n: i32,
}

const fn made(n: i32) -> D {
    let d = D(n);
    d
}
const fn passed(d: D) -> D {
    loop {
        return d;
    }
}
const fn checked(d: D, b: bool) -> D {
    if b {
        panic!()
    }
    d
}
const fn wrapped(d: D) -> Result<W, i32> {
    let r = Ok(W { d, n: 5 });
    r
}

const X: D = passed(made(1));
const Y: &D = &D(2);
const Z: i32 = {
    let _none: Option<D> = None;
    let _no: [D; 0] = [];
    3
};
static S: (D, i32) = (checked(made(4), false), Z);

fn main() {
    X;
    println!("{} {} {}", Y.0, S.0.0, S.1);
    let n = &(D(6), 7).1;
    println!("{n}");
    if let Ok(w) = wrapped(const { made(8) }) {
        println!("{} {}", w.n, w.d.0);
    }
}
