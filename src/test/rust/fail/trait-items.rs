// the items of an impl against those of its trait

trait Named {
    const NAME: &'static str;
    const SIZE: usize = 1;
    type Kind;
}

struct B;

impl Named for B {
    const OTHER: u32 = 3;
    type Kind = ();
    type More = ();
}

fn main() {}
