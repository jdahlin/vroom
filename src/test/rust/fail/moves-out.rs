// Values with destructors that are moved out of what does not own them.
struct D(u8);

impl Drop for D {
    fn drop(&mut self) {}
}

struct Whole {
    part: D,
    other: D,
}

impl Drop for Whole {
    fn drop(&mut self) {}
}

static KEPT: D = D(1);

fn main() {
    let d = D(1);
    let r = &d;
    let a = *r;
    let pair = &(D(2), 3);
    let b = pair.0;
    let array = [D(1), D(2)];
    let c = array[0];
    let e = KEPT;
    let w = Whole { part: D(1), other: D(2) };
    let part = w.part;
    let Whole { other, .. } = Whole { part: D(1), other: D(2) };
    if let Some(x) = *&Some(D(3)) {}
}
