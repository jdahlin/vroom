// A value whose destructor would run in code that constants may use.
struct D(i32);

impl Drop for D {
    fn drop(&mut self) {}
}

static S: i32 = {
    let _ = D(2);
    let r = &(1, D(3));
    r.0
};

const fn parameter(_d: D) {}
const fn twice(b: bool) -> i32 {
    let _d = D(5);
    if b {
        return 1;
    }
    2
}

fn main() {
    const {
        let _d = D(6);
    }
    let _d = D(S);
}
