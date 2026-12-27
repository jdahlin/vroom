// const { }: what it may not use.
fn made() -> u32 {
    1
}

struct D(i32);

impl Drop for D {
    fn drop(&mut self) {}
}

fn calls() {
    let _c = const { made() };
    let d = D(1);
    let _e = [d; 2];
}

fn main() {
    let n = 3;
    let _a = [const { n }; 2];
    let _b = const {
        let f = |x: i32| x + n;
        1
    };
    loop {
        const { break }
    }
    const { return };
}
