// cfg_select!: the first arm whose predicate holds, among items, as an
// expression, a type and in a pattern's place
cfg_select! {
    windows => {
        fn family() -> &'static str { "windows" }
    }
    unix => {
        fn family() -> &'static str { "unix" }
        const SEPARATOR: char = '/';
    }
    _ => {
        compile_error!("neither");
    }
}

cfg_select! {
    any() => { struct Never; }
    _ => { struct Always(i32); }
}

type Word = cfg_select! {
    target_pointer_width = "64" => u64,
    _ => u32,
};

struct Counter {
    n: u32,
}

impl Counter {
    cfg_select! {
        all(unix, not(windows)) => {
            fn step(&mut self) -> u32 { self.n += 2; self.n }
        }
        _ => {
            fn step(&mut self) -> u32 { self.n += 1; self.n }
        }
    }
}

macro_rules! chosen {
    ($($when:meta => $value:expr),*; $other:expr) => {
        cfg_select! { $($when => { $value })* _ => { $other } }
    };
}

fn main() {
    println!("{} {}", family(), SEPARATOR);
    let word = cfg_select! {
        target_endian = "big" => "big",
        target_endian = "little" => "little",
        _ => 1 + undefined_names_are_not_looked_at,
    };
    println!("{word} {}", std::mem::size_of::<Word>());
    let mut c = Counter { n: 1 };
    println!("{} {}", c.step(), c.step());
    println!("{}", Always(7).0);
    cfg_select! {
        windows => { println!("statement on windows"); }
        _ => {
            println!("statement");
            let hidden = 3;
        }
    }
    println!("{hidden}");
    println!("{}", chosen!(windows => 1, unix => 2; 3));
    println!("{}", chosen!(windows => 1; 3));
    let made = cfg_select! {
        true => {{
            let a = 4;
            a * a
        }}
        false => { 0 }
    };
    println!("{made}");
}
