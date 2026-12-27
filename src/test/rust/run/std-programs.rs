/* rust-run-needs: std */
// a calculator, a tree with weak parents, shortest paths, word counts
use std::cell::{Cell, RefCell};
use std::cmp::Reverse;
use std::collections::{BTreeMap, BinaryHeap, HashMap, HashSet, VecDeque};
use std::fmt;
use std::rc::{Rc, Weak};

#[derive(Debug, Clone, PartialEq)]
enum Token {
    Number(f64),
    Op(char),
    Open,
    Close,
}
#[derive(Debug)]
enum ParseError {
    Unexpected(char, usize),
    End,
}
impl fmt::Display for ParseError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            ParseError::Unexpected(c, at) => write!(f, "unexpected {:?} at {}", c, at),
            ParseError::End => f.write_str("end of input"),
        }
    }
}
impl std::error::Error for ParseError {}
fn lex(s: &str) -> Result<Vec<Token>, ParseError> {
    let mut out = Vec::new();
    let mut chars = s.char_indices().peekable();
    while let Some(&(at, c)) = chars.peek() {
        match c {
            ' ' => {
                chars.next();
            }
            '0'..='9' | '.' => {
                let mut text = String::new();
                while let Some(&(_, d)) = chars.peek() {
                    if d.is_ascii_digit() || d == '.' {
                        text.push(d);
                        chars.next();
                    } else {
                        break;
                    }
                }
                out.push(Token::Number(
                    text.parse().map_err(|_| ParseError::Unexpected(c, at))?,
                ));
            }
            '+' | '-' | '*' | '/' => {
                out.push(Token::Op(c));
                chars.next();
            }
            '(' => {
                out.push(Token::Open);
                chars.next();
            }
            ')' => {
                out.push(Token::Close);
                chars.next();
            }
            _ => return Err(ParseError::Unexpected(c, at)),
        }
    }
    Ok(out)
}
struct Parser {
    tokens: Vec<Token>,
    at: usize,
}
impl Parser {
    fn peek(&self) -> Option<&Token> {
        self.tokens.get(self.at)
    }
    fn next(&mut self) -> Option<Token> {
        let t = self.tokens.get(self.at).cloned();
        self.at += 1;
        t
    }
    fn expr(&mut self) -> Result<f64, ParseError> {
        let mut v = self.term()?;
        while let Some(Token::Op(c @ ('+' | '-'))) = self.peek().cloned() {
            self.next();
            let r = self.term()?;
            if c == '+' {
                v += r
            } else {
                v -= r
            }
        }
        Ok(v)
    }
    fn term(&mut self) -> Result<f64, ParseError> {
        let mut v = self.atom()?;
        loop {
            match self.peek() {
                Some(Token::Op('*')) => {
                    self.next();
                    v *= self.atom()?;
                }
                Some(Token::Op('/')) => {
                    self.next();
                    v /= self.atom()?;
                }
                _ => break Ok(v),
            }
        }
    }
    fn atom(&mut self) -> Result<f64, ParseError> {
        match self.next().ok_or(ParseError::End)? {
            Token::Number(n) => Ok(n),
            Token::Op('-') => Ok(-self.atom()?),
            Token::Open => {
                let v = self.expr()?;
                self.next();
                Ok(v)
            }
            Token::Op(c) => Err(ParseError::Unexpected(c, self.at)),
            Token::Close => Err(ParseError::Unexpected(')', self.at)),
        }
    }
}
fn eval(s: &str) -> Result<f64, Box<dyn std::error::Error>> {
    let tokens = lex(s)?;
    Ok(Parser { tokens, at: 0 }.expr()?)
}

#[derive(Debug)]
struct Node {
    name: String,
    parent: RefCell<Weak<Node>>,
    children: RefCell<Vec<Rc<Node>>>,
    visits: Cell<u32>,
}
impl Node {
    fn new(name: &str) -> Rc<Node> {
        Rc::new(Node {
            name: name.to_owned(),
            parent: RefCell::new(Weak::new()),
            children: RefCell::default(),
            visits: Cell::new(0),
        })
    }
    fn add(self: &Rc<Self>, child: Rc<Node>) {
        *child.parent.borrow_mut() = Rc::downgrade(self);
        self.children.borrow_mut().push(child);
    }
    fn depth(&self) -> usize {
        self.visits.set(self.visits.get() + 1);
        self.parent.borrow().upgrade().map_or(0, |p| 1 + p.depth())
    }
}
impl Drop for Node {
    fn drop(&mut self) {
        println!("drop {} ({})", self.name, self.visits.get());
    }
}

fn dijkstra(g: &HashMap<u32, Vec<(u32, u64)>>, from: u32) -> BTreeMap<u32, u64> {
    let mut best = BTreeMap::new();
    let mut heap = BinaryHeap::new();
    heap.push(Reverse((0u64, from)));
    while let Some(Reverse((d, n))) = heap.pop() {
        if best.contains_key(&n) {
            continue;
        }
        best.insert(n, d);
        for &(to, w) in g.get(&n).into_iter().flatten() {
            heap.push(Reverse((d + w, to)));
        }
    }
    best
}
fn main() {
    for s in ["1 + 2 * 3", "(1+2)*-3/4", "2 $ 3", "1 +", ")"].iter() {
        match eval(s) {
            Ok(v) => println!("{} = {}", s, v),
            Err(e) => println!("{}: {}", s, e),
        }
    }
    let root = Node::new("root");
    let leaf = Node::new("leaf");
    {
        let mid = Node::new("mid");
        mid.add(leaf.clone());
        root.add(mid);
    }
    println!(
        "{} {} {}",
        leaf.depth(),
        Rc::strong_count(&leaf),
        Rc::weak_count(&root)
    );
    drop(root);
    println!("{}", leaf.depth());
    let mut g: HashMap<u32, Vec<(u32, u64)>> = HashMap::new();
    for &(a, b, w) in &[
        (1, 2, 7),
        (1, 3, 9),
        (1, 6, 14),
        (2, 3, 10),
        (2, 4, 15),
        (3, 4, 11),
        (3, 6, 2),
        (4, 5, 6),
        (6, 5, 9),
    ] {
        g.entry(a).or_default().push((b, w));
        g.entry(b).or_insert_with(Vec::new).push((a, w));
    }
    println!("{:?}", dijkstra(&g, 1));
    let text = "the quick brown fox jumps over the lazy dog the end";
    let mut count: HashMap<&str, usize> = HashMap::new();
    for w in text.split_whitespace() {
        *count.entry(w).or_insert(0) += 1;
    }
    let mut v: Vec<_> = count.iter().collect();
    v.sort_by(|a, b| b.1.cmp(a.1).then(a.0.cmp(b.0)));
    println!("{:?}", &v[..3]);
    let q: VecDeque<_> = (0..5).collect();
    println!(
        "{:?} {:?}",
        q,
        q.iter().rev().step_by(2).collect::<Vec<_>>()
    );
    let u: HashSet<char> = text.chars().filter(|c| c.is_alphabetic()).collect();
    println!("{}", u.len());
    let s: String = text
        .split(' ')
        .map(|w| {
            let mut c = w.chars();
            c.next()
                .map(|f| f.to_uppercase().collect::<String>() + c.as_str())
                .unwrap_or_default()
        })
        .collect::<Vec<_>>()
        .join(" ");
    println!(
        "{s} {0:>5}|{1:<8.3}|{2:^9}|{3:#010b}",
        42, 3.14159, "mid", 5
    );
}
