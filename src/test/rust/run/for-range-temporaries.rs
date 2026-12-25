// what the ends of a `for` loop's range leave behind is dropped once, after
// the loop
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
fn made(n: i32) -> (i32, D) {
    (n, D(n))
}
fn leaves() -> i32 {
    for i in made(4).0.. {
        if i == 6 {
            return i;
        }
        println!("{i}");
    }
    0
}
fn main() {
    for _ in 0..made(0).0 {}
    println!("a");
    for i in 0..made(3).0 {
        println!("{i}");
    }
    println!("b");
    for i in made(1).0..=made(3).0 {
        if i == 2 {
            continue;
        }
        println!("{i}");
    }
    println!("c");
    for i in made(5).0..made(9).0 {
        let _d = D(100 + i);
        if i == 6 {
            break;
        }
    }
    println!("{}", leaves());
    'outer: for i in 0..made(2).0 {
        for j in 0..made(10 + i).0 {
            if j == 1 {
                continue 'outer;
            }
            println!("{i} {j}");
        }
    }
    println!("end");
}
