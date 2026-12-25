// an enum has no tag where its largest variant has a value that is never some
// others: a bool, a character, another enum's tag, a reference
use std::mem::size_of;

#[derive(Clone, Copy, PartialEq, PartialOrd, Debug)]
enum Sign {
    Less = -1,
    Same,
    More,
}

#[repr(u8)]
#[derive(Clone, Copy, PartialEq, Debug)]
enum Full {
    First = 3,
    Last = 9,
}

#[derive(Clone, Copy, PartialEq, PartialOrd, Debug)]
enum Three {
    None,
    One(bool),
    Two,
}

#[derive(Clone, Copy, PartialEq, PartialOrd, Debug)]
enum Around {
    Small(u16),
    Large(u32, bool),
    Nothing,
    Other { n: u8 },
}

#[derive(Clone, Copy, PartialEq, Debug)]
enum Outer {
    A(Three),
    B,
    C,
}

struct Holder<'a> {
    count: u32,
    sign: Sign,
    text: Option<&'a str>,
}

static TABLE: [Option<bool>; 4] = [None, Some(true), Some(false), None];
static THREE: [Three; 4] = [Three::Two, Three::None, Three::One(true), Three::One(false)];
const NESTED: [Option<Option<char>>; 3] = [None, Some(None), Some(Some('x'))];
const fn around(n: u32) -> Around {
    match n {
        0 => Around::Small(7),
        1 => Around::Large(8, false),
        2 => Around::Nothing,
        _ => Around::Other { n: 9 },
    }
}
const AROUND: [Around; 4] = [around(0), around(1), around(2), around(3)];

fn number(t: Three) -> u32 {
    match t {
        Three::None => 0,
        Three::One(false) => 1,
        Three::One(true) => 2,
        Three::Two => 3,
    }
}

fn outer(o: &Outer) -> u32 {
    match o {
        Outer::B => 10,
        Outer::A(Three::Two) => 11,
        Outer::A(t) => number(*t),
        Outer::C => 12,
    }
}

fn main() {
    println!("{} {} {}", size_of::<Option<bool>>(), size_of::<Option<char>>(), size_of::<Option<Option<bool>>>());
    println!("{} {} {}", size_of::<Option<Sign>>(), size_of::<Option<Full>>(), size_of::<Three>());
    println!("{} {} {}", size_of::<Around>(), size_of::<Outer>(), size_of::<Option<Outer>>());
    println!("{} {} {}", size_of::<Option<Holder>>(), size_of::<Option<[bool; 3]>>(), size_of::<Option<(u16, bool)>>());
    println!("{} {}", size_of::<Option<u8>>(), size_of::<Option<Option<u32>>>());
    for t in &TABLE {
        println!("{:?} {}", t, t.is_none());
    }
    for t in &THREE {
        println!("{:?} {} {}", t, number(*t), *t < Three::One(true));
    }
    for n in &NESTED {
        match n {
            None => println!("none"),
            Some(None) => println!("some none"),
            Some(Some(c)) => println!("{}", c),
        }
    }
    for (i, a) in AROUND.iter().enumerate() {
        println!("{:?} {} {}", a, *a == around(i as u32), *a < Around::Nothing);
    }
    for s in &[None, Some(Sign::Less), Some(Sign::Same), Some(Sign::More)] {
        println!("{:?} {}", s, *s > Some(Sign::Less));
    }
    println!("{:?} {:?}", Some(Full::First), None::<Full>);
    for o in &[Outer::A(Three::None), Outer::A(Three::One(true)), Outer::A(Three::Two), Outer::B, Outer::C] {
        println!("{:?} {}", o, outer(o));
    }
    let mut a = around(1);
    if let Around::Large(n, yes) = &mut a {
        *n += 1;
        *yes = true;
    }
    println!("{:?}", a);
    a = Around::Other { n: 1 };
    println!("{:?}", a);
    let mut h = Some(Holder { count: 1, sign: Sign::More, text: None });
    if let Some(h) = &mut h {
        h.text = Some("text");
        h.count += 1;
    }
    if let Some(Holder { count, sign, text: Some(t) }) = &h {
        println!("{} {:?} {}", count, sign, t);
    }
    h = None;
    println!("{}", h.is_none());
}
