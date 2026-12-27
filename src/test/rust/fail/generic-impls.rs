/* a generic impl's items against what its trait declares */
trait Shape {
    type Unit;
    const N: u32;
    fn size(&self) -> u32;
    fn unit(&self) -> Self::Unit;
    fn with<U: Copy>(&self, x: U) -> U;
}
trait Into2<T> {
    fn into2(self) -> T;
}
struct G<T>(T);

impl<T: Copy> Shape for G<T> {
    type Unit = T;
    const N: bool = true;
    fn size(&self) -> u8 {
        1
    }
    fn unit(&self) -> T {
        self.0
    }
    fn with<V: Copy>(&self, x: V) -> T {
        self.0
    }
}
impl<A, B> Into2<A> for (A, B) {
    fn into2(self) -> B {
        self.1
    }
}
impl<A> Into2<u8> for G<A> {
    fn into2(self) -> Unknown {
        1
    }
}

fn main() {}
