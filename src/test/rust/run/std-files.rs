/* rust-run-needs: std */
// a JSON reader, a hasher, paths, files and processes; main returns an Err
use std::cell::{Ref, RefCell, RefMut, UnsafeCell};
use std::cmp::Ordering;
use std::collections::*;
use std::error::Error;
use std::fmt;
use std::hash::{BuildHasher, Hash, Hasher};
use std::mem;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::rc::Rc;
use std::{env, fs};
#[derive(Debug, Clone, Copy, PartialEq, PartialOrd)]
struct F(f64);
impl Eq for F {}
impl Ord for F {
    fn cmp(&self, o: &Self) -> Ordering {
        self.partial_cmp(o).unwrap_or(Ordering::Equal)
    }
}
#[derive(Clone, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
enum Json {
    Null,
    Bool(bool),
    Num(i64),
    Str(String),
    Arr(Vec<Json>),
    Obj(BTreeMap<String, Json>),
}
impl fmt::Display for Json {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Json::Null => write!(f, "null"),
            Json::Bool(b) => write!(f, "{}", b),
            Json::Num(n) => write!(f, "{}", n),
            Json::Str(s) => write!(f, "{:?}", s),
            Json::Arr(a) => {
                write!(f, "[")?;
                for (i, x) in a.iter().enumerate() {
                    if i != 0 {
                        write!(f, ",")?
                    }
                    write!(f, "{}", x)?;
                }
                write!(f, "]")
            }
            Json::Obj(o) => {
                f.write_str("{")?;
                let mut first = true;
                for (k, v) in o {
                    if !mem::replace(&mut first, false) {
                        f.write_str(",")?;
                    }
                    write!(f, "{:?}:{}", k, v)?;
                }
                f.write_str("}")
            }
        }
    }
}
struct P<'a> {
    s: &'a [u8],
    at: usize,
}
type R<T> = Result<T, Box<dyn Error>>;
impl<'a> P<'a> {
    fn ws(&mut self) {
        while matches!(self.s.get(self.at), Some(b' ' | b'\n' | b'\t')) {
            self.at += 1;
        }
    }
    fn eat(&mut self, c: u8) -> R<()> {
        self.ws();
        if self.s.get(self.at) == Some(&c) {
            self.at += 1;
            Ok(())
        } else {
            Err(format!("expected {:?} at {}", c as char, self.at).into())
        }
    }
    fn value(&mut self) -> R<Json> {
        self.ws();
        let rest = &self.s[self.at..];
        Ok(match rest {
            [b'n', b'u', b'l', b'l', ..] => {
                self.at += 4;
                Json::Null
            }
            [b't', b'r', b'u', b'e', ..] => {
                self.at += 4;
                Json::Bool(true)
            }
            r if r.starts_with(b"false") => {
                self.at += 5;
                Json::Bool(false)
            }
            [b'"', ..] => Json::Str(self.string()?),
            [b'-' | b'0'..=b'9', ..] => {
                let n = rest
                    .iter()
                    .take_while(|c| **c == b'-' || c.is_ascii_digit())
                    .count();
                self.at += n;
                Json::Num(std::str::from_utf8(&rest[..n])?.parse()?)
            }
            [b'[', ..] => {
                self.at += 1;
                let mut v = vec![];
                loop {
                    self.ws();
                    if self.s.get(self.at) == Some(&b']') {
                        self.at += 1;
                        break;
                    }
                    v.push(self.value()?);
                    self.ws();
                    if self.s.get(self.at) == Some(&b',') {
                        self.at += 1;
                    }
                }
                Json::Arr(v)
            }
            [b'{', ..] => {
                self.at += 1;
                let mut m = BTreeMap::new();
                'fields: loop {
                    self.ws();
                    match self.s.get(self.at) {
                        Some(b'}') => {
                            self.at += 1;
                            break 'fields;
                        }
                        Some(b',') => {
                            self.at += 1;
                            continue 'fields;
                        }
                        None => return Err("unclosed".into()),
                        _ => {}
                    }
                    let k = self.string()?;
                    self.eat(b':')?;
                    m.insert(k, self.value()?);
                }
                Json::Obj(m)
            }
            [] => return Err("empty")?,
            [c, ..] => return Err(Box::from(format!("bad byte {}", c))),
        })
    }
    fn string(&mut self) -> R<String> {
        self.eat(b'"')?;
        let from = self.at;
        while *self.s.get(self.at).ok_or("no end quote")? != b'"' {
            self.at += 1;
        }
        self.at += 1;
        Ok(String::from_utf8(self.s[from..self.at - 1].to_vec())?)
    }
}
struct Fnv(u64);
impl Hasher for Fnv {
    fn finish(&self) -> u64 {
        self.0
    }
    fn write(&mut self, b: &[u8]) {
        for x in b {
            self.0 = (self.0 ^ u64::from(*x)).wrapping_mul(0x100000001b3);
        }
    }
}
#[derive(Clone, Default)]
struct FnvB;
impl BuildHasher for FnvB {
    type Hasher = Fnv;
    fn build_hasher(&self) -> Fnv {
        Fnv(0xcbf29ce484222325)
    }
}
struct Memo<A, R> {
    f: fn(&Memo<A, R>, A) -> R,
    seen: RefCell<HashMap<A, R, FnvB>>,
}
impl<A: Hash + Eq + Clone, R: Clone> Memo<A, R> {
    fn get(&self, a: A) -> R {
        if let Some(r) = self.seen.borrow().get(&a) {
            return r.clone();
        }
        let r = (self.f)(self, a.clone());
        self.seen.borrow_mut().insert(a, r.clone());
        r
    }
}
fn evens<'a>(v: &'a [i32]) -> Box<dyn Iterator<Item = &'a i32> + 'a> {
    Box::new(v.iter().filter(|x| **x % 2 == 0))
}
fn total(it: &mut dyn Iterator<Item = i32>) -> i32 {
    it.sum()
}
fn first_char(s: &str) -> Option<char> {
    let l = s.lines().next()?;
    let c = l.chars().next()?;
    Some(c.to_ascii_uppercase())
}
fn main() -> Result<(), Box<dyn Error>> {
    let j = P {
        s: br#" {"b": [1, -2, true, null, "x\y"], "a": {"n": false}} "#,
        at: 0,
    }
    .value()?;
    println!("{}\n{:?}", j, j);
    for bad in [
        "[1, ?]",
        "{\"a\" 1}",
        "\"abc",
        "",
        "{",
        "99999999999999999999",
    ] {
        println!(
            "{}",
            P {
                s: bad.as_bytes(),
                at: 0
            }
            .value()
            .unwrap_err()
        );
    }
    let fib = Memo {
        f: |m: &Memo<u64, u64>, n| {
            if n < 2 {
                n
            } else {
                m.get(n - 1) + m.get(n - 2)
            }
        },
        seen: Default::default(),
    };
    println!("{}", fib.get(50));
    let mut v = vec![F(2.5), F(-1.0), F(9.0)];
    v.sort();
    println!(
        "{:?} {:?} {:?}",
        v,
        v.iter().max(),
        v.iter().map(|f| f.0).fold(f64::NEG_INFINITY, f64::max)
    );
    v.sort_by(|a, b| b.cmp(a));
    println!("{:?}", v);
    let mut w = vec!["ccc", "a", "bb"];
    w.sort_by_key(|s| s.len());
    println!("{:?} {:?}", w, w.binary_search_by(|p| p.len().cmp(&2)));
    println!(
        "{:?} {} {:?} {:?}",
        evens(&[1, 2, 3, 4]).collect::<Vec<_>>(),
        total(&mut (1..4).chain(7..9)),
        first_char("xyz\n"),
        first_char("")
    );
    println!(
        "{:?}",
        (1..)
            .scan(1, |s, x| {
                *s *= x;
                if *s > 1000 {
                    None
                } else {
                    Some(*s)
                }
            })
            .skip_while(|x| *x < 3)
            .inspect(|_| ())
            .collect::<Vec<i32>>()
    );
    let (a, b): (Vec<_>, Vec<_>) = [(1, 'a'), (2, 'b')].iter().cloned().unzip();
    println!(
        "{:?} {:?} {:?}",
        a,
        b,
        [1, 2, 3].iter().cycle().skip(2).take(4).collect::<Vec<_>>()
    );
    println!(
        "{:?} {:?} {:?}",
        [1.5, 0.5]
            .iter()
            .cloned()
            .min_by(|a: &f64, b| a.partial_cmp(b).unwrap()),
        "abc".chars().rev().collect::<String>(),
        "zebra".bytes().max()
    );
    println!(
        "{} {} {:?}",
        (1..=3).all(|x| x > 0),
        (1..=3).any(|x| x > 3),
        (1..=3).map(|x| x * x).rev().last()
    );
    println!(
        "{:?} {:?}",
        [1, 2, 3].iter().cmp([1, 3].iter()),
        vec![1, 2] < vec![1, 2, 0]
    );
    let s = Rc::new(RefCell::new(vec![1]));
    {
        let mut m: RefMut<Vec<i32>> = s.borrow_mut();
        m.push(2);
        println!("{}", s.try_borrow().is_err());
    }
    let r: Ref<[i32]> = Ref::map(s.borrow(), |v| &v[..]);
    println!("{:?} {}", &*r, r.len());
    drop(r);
    println!("{:?}", Rc::try_unwrap(s).map(RefCell::into_inner));
    let mut a = [3, 1, 2];
    let mut b = [9; 3];
    mem::swap(&mut a, &mut b);
    let t = mem::take(&mut b[0]);
    println!(
        "{:?} {:?} {} {}",
        a,
        b,
        t,
        mem::size_of::<Option<Box<u8>>>()
    );
    if let [x, rest @ ..] = &mut b {
        *x = 5;
        rest.reverse();
    }
    println!(
        "{:?} {:?}",
        b,
        b.iter().copied().fold(0, |a: i32, b| a.max(b))
    );
    println!(
        "{:>1$} {:.*} {:>w$.p$} {:+} {:#x} {:#?}",
        5,
        4,
        1.23456,
        2.71828,
        7,
        255,
        (1, "a"),
        w = 8,
        p = 3
    );
    println!("{{}} {:?} {:?} {}", 'q', '\'', '\u{1F600}'.len_utf8());
    println!(
        "{:?} {:5}|{:<5}|{:^5}|{:>5}",
        "tab\t\u{7f}é", true, 'c', "é", 1.5
    );
    println!(
        "{:e} {:?} {:?} {}",
        0.00012,
        1e15,
        1.0f32 / 3.0,
        f64::MIN_POSITIVE > 0.0
    );
    let p: PathBuf = ["/usr", "lib", "x.tar.gz"].iter().collect();
    println!(
        "{} {:?} {:?} {:?} {:?}",
        p.display(),
        p.file_stem(),
        p.extension(),
        p.parent(),
        p.strip_prefix("/usr")
    );
    println!(
        "{:?} {:?}",
        Path::new("a/../b/./c")
            .components()
            .map(|c| c.as_os_str().to_string_lossy().into_owned())
            .collect::<Vec<_>>(),
        p.with_extension("zip")
    );
    let d = env::temp_dir().join(format!("vroom-c6-{}", std::process::id()));
    fs::create_dir_all(d.join("in/ner"))?;
    fs::write(d.join("a.txt"), "hello\nworld\n")?;
    fs::copy(d.join("a.txt"), d.join("in/b.txt"))?;
    let mut names: Vec<String> = fs::read_dir(&d)?
        .map(|e| e.map(|e| e.file_name().into_string().unwrap()))
        .collect::<Result<_, _>>()?;
    names.sort();
    println!(
        "{:?} {} {:?}",
        names,
        fs::metadata(d.join("in/b.txt"))?.len(),
        fs::read_to_string(d.join("none")).map_err(|e| e.kind())
    );
    fs::rename(d.join("a.txt"), d.join("c.txt"))?;
    println!("{}", d.join("c.txt").exists());
    fs::remove_dir_all(&d)?;
    println!("{}", d.exists());
    let o = Command::new("sh")
        .arg("-c")
        .arg("echo out $X; echo err >&2; exit 3")
        .env("X", "y")
        .output()?;
    println!(
        "{:?} {:?} {:?}",
        o.status.code(),
        String::from_utf8_lossy(&o.stdout),
        String::from_utf8(o.stderr)?
    );
    println!("{}", Command::new("/no/such").spawn().is_err());
    println!(
        "{:?}",
        "a=1;b=2"
            .split(';')
            .filter_map(|kv| {
                let mut p = kv.split('=');
                Some((p.next()?, p.next()?.parse::<i32>().ok()?))
            })
            .collect::<HashMap<_, _>>()
            .get("b")
    );
    let c = UnsafeCell::new(1);
    unsafe {
        *c.get() += 1;
    }
    println!("{}", c.into_inner());
    println!(
        "{:?}",
        char::from_digit(7, 10)
            .and_then(|c| c.to_digit(8))
            .ok_or("no")?
    );
    println!(
        "{:?} {:?}",
        'ß'.is_lowercase(),
        "ß→".escape_unicode().to_string()
    );
    println!(
        "{} {} {}",
        0b1011u8.count_ones(),
        1u32.leading_zeros(),
        12u8.reverse_bits()
    );
    println!(
        "{:?} {:?}",
        5i32.overflowing_sub(i32::MIN),
        u32::from_be_bytes([1, 2, 3, 4]).to_le_bytes()
    );
    println!(
        "{:?} {}",
        i64::MAX.checked_mul(2),
        (-5i32).signum() * 5i32.abs()
    );
    Err(Box::<dyn Error + Send + Sync>::from("done"))
}
