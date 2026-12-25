/* rust-run-needs: core */
// Box, Vec and String of Rust's own alloc
struct D(u32); impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0); } }
trait T { fn n(&self) -> u32; fn up(&mut self) {} } impl T for D { fn n(&self) -> u32 { self.0 } fn up(&mut self) { self.0 += 1; } }
enum List { Nil, Cons(u32, Box<List>) }
fn sum(l: &List) -> u32 { match l { List::Nil => 0, List::Cons(n, rest) => n + sum(rest) } }
fn boxes() {
    let a = Box::new(5); println!("{}", *a + 1); let b = Box::new(D(1)); println!("{} {}", b.0, b.n());
    let d = *b; println!("moved {}", d.0); let mut c: Box<dyn T> = Box::new(D(2)); c.up(); println!("dyn {}", c.n());
    let s: Box<[u32]> = Box::new([1, 2, 3]); println!("{}", s.len()); let mut m = Box::new((D(3), D(4))); m.0 = D(5); let x = m.1; println!("x {}", x.0);
    let l = List::Cons(1, Box::new(List::Cons(2, Box::new(List::Nil)))); println!("{}", sum(&l));
    let y = Box::new(D(6)).0; println!("y {}", y); println!("size {} {}", std::mem::size_of::<Box<u8>>(), std::mem::size_of::<Option<Box<dyn T>>>());
}
fn vectors() {
    let mut v = Vec::new(); for i in 0..10 { v.push(i * 2); } let p = v.pop(); println!("{} {} {:?}", v.len(), v[3], p);
    let s: i32 = v.iter().sum(); println!("{}", s);
    let w = vec![1, 2, 3]; println!("{:?}", w); let z = vec![7u8; 4]; println!("{:?}", z);
    let mut d = vec![D(1), D(2), D(3)]; let x = d.remove(1); println!("{}", x.0); d.push(D(4)); d.truncate(1); println!("len {}", d.len());
    let c: Vec<i32> = w.iter().map(|x| x * x).filter(|x| x % 2 == 1).collect(); println!("{:?}", c);
    for e in d { println!("it {}", e.0); }
}
fn strings() {
    let mut s = String::new(); s.push('a'); s.push_str("bcd"); println!("{} {}", s, s.len()); let t = String::from("x") + &s; println!("{t}");
    let f = format!("{}-{:03}", t, 7); println!("{f}"); println!("{}", 42.to_string()); let u = "hello world".to_uppercase(); println!("{u}");
    let w: Vec<&str> = "a b c".split(' ').collect(); println!("{:?} {}", w, w.join("+")); println!("{:?}", "héj".chars().rev().collect::<String>());
    println!("{}", "abc".to_owned() == "abc"); println!("{}", "a-b".replace("-", "+")); let mut b = String::from("abc"); b.insert(1, 'z'); println!("{b} {:?}", b.find('c'));
}
fn main() { boxes(); vectors(); strings(); }
