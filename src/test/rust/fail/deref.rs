/* Overloaded dereferences */
mod deref {
    use std::ops::Deref;
    struct H(i32, [i32; 2]);
    struct T { x: i32 }
    struct D { t: T }
    impl Deref for D { type Target = T; fn deref(&self) -> &T { &self.t } }
    fn want(t: &mut T) { }
    fn wants(t: &H) { }
    pub fn main() {
        let h = H(1, [1, 2]);
        *h;
        let mut d = D { t: T { x: 1 } };
        d.x = 2;
        d.y;
        d.z();
        let r = &mut d.x;
        want(&mut d);
        wants(&d);
        d[0];
    }
}
mod deref_mut_of_immutable {
    use std::ops::{Deref, DerefMut};
    struct D { t: [i32; 2] }
    impl Deref for D { type Target = [i32; 2]; fn deref(&self) -> &[i32; 2] { &self.t } }
    impl DerefMut for D { fn deref_mut(&mut self) -> &mut [i32; 2] { &mut self.t } }
    pub fn main() {
        let d = D { t: [1, 2] };
        d[0] = 1;
        let r = &d;
        r[0] = 1;
    }
}
fn main() {}
