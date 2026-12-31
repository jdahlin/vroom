// what == and < are given is borrowed, also when it has no size and a
// destructor: it was moved, which nothing had planned
struct Mark;
impl Drop for Mark {
    fn drop(&mut self) {
        println!("dropped");
    }
}
impl PartialEq for Mark {
    fn eq(&self, _: &Mark) -> bool {
        println!("eq");
        true
    }
}
impl PartialOrd for Mark {
    fn partial_cmp(&self, _: &Mark) -> Option<std::cmp::Ordering> {
        println!("cmp");
        Some(std::cmp::Ordering::Equal)
    }
}

fn same<T: PartialEq>(a: &T, b: &T) -> bool {
    *a == *b
}

fn less<T: PartialOrd>(a: T, b: T) -> bool {
    let is = a < b;
    println!("compared");
    is
}

fn main() {
    let (a, b) = (Mark, Mark);
    println!("{}", a == b);
    println!("{}", a != b);
    println!("{}", same(&a, &b));
    println!("{}", less(Mark, Mark));
    println!("{}", Mark == Mark);
    println!("end");
}
