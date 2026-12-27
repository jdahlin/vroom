// A local with more bytes than there may be, said once in a body.
fn first() {
    let _a: [u64; 1 << 62] = [0; 1 << 62];
}

fn main() {
    first();
}
