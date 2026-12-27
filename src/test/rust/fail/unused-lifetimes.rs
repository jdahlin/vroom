#![deny(unused_lifetimes, single_use_lifetimes)]

struct Holder<'a>(&'a u32);

fn never<'a>(_: u32) {}
fn once<'a>(x: &'a u32) -> u32 {
    *x
}
fn twice<'a>(x: &'a u32, _: &u32) -> &'a u32 {
    x
}
fn either<'a, 'b>(x: &'a u32, _: &'b u32) -> &'a u32 {
    x
}

impl<'a> Holder<'a> {
    fn get(&self) -> u32 {
        *self.0
    }
    fn inner<'x>(&self) {}
}

fn main() {
    let x = 1;
    never(x);
    once(&x);
    twice(&x, &x);
    either(&x, &x);
    let h = Holder(&x);
    h.get();
    h.inner();
}
