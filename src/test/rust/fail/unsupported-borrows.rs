// Values with a destructor that are borrowed where they are made, or move
// through a pattern or a method's `self`.
struct D(u8);

impl Drop for D {
    fn drop(&mut self) {}
}

enum E {
    A(u8),
    B,
}

impl Drop for E {
    fn drop(&mut self) {}
}

impl D {
    fn finish(self) {}
}

const VALUE: D = D(1);
static LASTS: D = D(1);

fn reads(_: &D) {}

fn main() {
    reads(&LASTS);
    reads(&D(1));
    let a = &D(1);
    let b = Some(&D(1));
    let c = &VALUE;
    let d = D(1);
    d.finish();
    let e = D(1);
    match e {
        x => {}
    }
    let f = D(1);
    if let x = f {}
    let g = E::A(1);
    match g {
        x @ E::A(_) => {}
        _ => {}
    }
}
