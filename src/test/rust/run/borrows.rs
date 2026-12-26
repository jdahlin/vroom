/* rust-run-needs: core */
/* rust-run-edition: 2021 */
/* What a borrow checker has to accept (Rust's RFC 2094, and what is promoted,
   extended or taken apart): each is one it is easy to refuse. */
use std::cell::RefCell;

struct Loud(u32);
impl Drop for Loud {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
impl Loud {
    fn change(&mut self) -> &mut u32 {
        &mut self.0
    }
    fn set(&mut self, to: u32) -> u32 {
        self.0 = to;
        to
    }
}
struct Holds<'a> {
    text: &'a mut [u8],
    at: usize,
}
impl<'a> Holds<'a> {
    fn next(&mut self) -> Option<&mut u8> {
        self.at += 1;
        self.text.get_mut(self.at - 1)
    }
    fn into(self) -> &'a mut [u8] {
        self.text
    }
}

fn used_no_more(mut x: u32) -> u32 {
    let r = &mut x;
    *r += 1;
    x += 1;
    let s = &x;
    let t = *s;
    let r = &mut x;
    *r += t;
    x
}

fn only_one_way<'a>(from: &'a mut [u8], which: bool) -> &'a mut [u8] {
    if which {
        let part = &mut from[..1];
        return part;
    }
    from[0] = 9;
    from
}

fn parts(mut both: (Loud, [u8; 4])) -> u32 {
    let a = &mut both.0;
    let [first, .., last] = &mut both.1;
    *first = 3;
    *last = *first + 1;
    a.0 += u32::from(*last);
    a.0
}

fn two_phases(mut l: Loud) -> u32 {
    let n = l.0;
    l.set(n + 1);
    l.set(l.0 + 1);
    *l.change() += 1;
    let mut list = [1, 2, 3];
    list[list[0] as usize] = list[2];
    list[1] + l.0
}

fn promoted() -> (&'static u32, &'static [u8], &'static mut [u8]) {
    (&7, &[1, 2], &mut [])
}

fn extended(seed: u32) -> u32 {
    let kept = &Loud(seed);
    let shown = Holds { text: &mut [1, 2, 3], at: 0 };
    let mut shown = shown.into().iter();
    kept.0 + u32::from(*shown.next().unwrap())
}

fn list_end(mut list: &mut Option<Box<Node>>) {
    while let Some(node) = list {
        list = &mut node.next;
    }
    *list = Some(Box::new(Node { value: 5, next: None }));
}
struct Node {
    value: u32,
    next: Option<Box<Node>>,
}

fn closures(mut x: u32) -> impl Fn() -> u32 {
    let mut add = |n| x += n;
    add(1);
    add(2);
    let show = || x + 1;
    let y = show();
    x += y;
    move || x
}

fn cells() -> u32 {
    let one = RefCell::new((1, 2));
    let sum = one.borrow().0 + one.borrow().1;
    one.borrow_mut().0 = sum;
    let shown = one.borrow().0;
    shown
}

fn main() {
    println!("{}", used_no_more(1));
    let mut bytes = [1, 2, 3];
    println!("{:?}", only_one_way(&mut bytes, true));
    println!("{:?}", only_one_way(&mut bytes, false));
    println!("{}", parts((Loud(1), [0; 4])));
    println!("{}", two_phases(Loud(10)));
    println!("{:?}", promoted());
    println!("{}", extended(20));
    let mut list = Some(Box::new(Node { value: 4, next: None }));
    list_end(&mut list);
    let first = list.as_ref().unwrap();
    println!("{} {}", first.value, first.next.as_ref().unwrap().value);
    println!("{}", closures(1)());
    println!("{}", cells());
    let mut holds = Holds { text: &mut bytes, at: 0 };
    while let Some(b) = holds.next() {
        *b += 1;
    }
    println!("{:?}", holds.into());
}
