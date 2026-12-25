/* rust-run-needs: std */
// a pool, locks, channels, thread locals, Any, readers and writers
use std::any::{Any, TypeId};
use std::io::{self, BufRead, BufReader, BufWriter, Cursor, Read, Seek, SeekFrom, Write};
use std::sync::{
    atomic::{AtomicBool, AtomicUsize, Ordering},
    mpsc::{self, Receiver, Sender},
    Arc, Barrier, Condvar, Mutex, Once, RwLock,
};
use std::thread;
use std::time::{Duration, Instant};
type Job = Box<dyn FnOnce() + Send + 'static>;
struct Pool {
    workers: Vec<Option<thread::JoinHandle<usize>>>,
    sender: Option<Sender<Job>>,
}
impl Pool {
    fn new(n: usize) -> Self {
        let (tx, rx) = mpsc::channel::<Job>();
        let rx: Arc<Mutex<Receiver<Job>>> = Arc::new(Mutex::new(rx));
        let workers = (0..n)
            .map(|_| {
                let rx = Arc::clone(&rx);
                Some(thread::spawn(move || {
                    let mut done = 0;
                    loop {
                        let job = rx.lock().unwrap().recv();
                        match job {
                            Ok(j) => {
                                j();
                                done += 1;
                            }
                            Err(_) => return done,
                        }
                    }
                }))
            })
            .collect();
        Pool {
            workers,
            sender: Some(tx),
        }
    }
    fn run<F>(&self, f: F)
    where
        F: FnOnce() + Send + 'static,
    {
        self.sender.as_ref().unwrap().send(Box::new(f)).unwrap();
    }
}
impl Drop for Pool {
    fn drop(&mut self) {
        drop(self.sender.take());
        let n: usize = self
            .workers
            .iter_mut()
            .map(|w| w.take().unwrap().join().unwrap())
            .sum();
        println!("{} jobs", n);
    }
}
static COUNT: AtomicUsize = AtomicUsize::new(0);
static READY: AtomicBool = AtomicBool::new(false);
static INIT: Once = Once::new();
thread_local! { static ID: std::cell::RefCell<Vec<u32>> = std::cell::RefCell::new(vec![1]); }
fn describe(v: &dyn Any) -> String {
    if let Some(i) = v.downcast_ref::<i32>() {
        format!("i32 {}", i)
    } else if let Some(s) = v.downcast_ref::<String>() {
        format!("string {}", s)
    } else if v.is::<&str>() {
        "str".into()
    } else {
        "?".to_string()
    }
}
struct Rot13<R>(R);
impl<R: Read> Read for Rot13<R> {
    fn read(&mut self, b: &mut [u8]) -> io::Result<usize> {
        let n = self.0.read(b)?;
        for c in &mut b[..n] {
            *c = match *c {
                b'a'..=b'm' | b'A'..=b'M' => *c + 13,
                b'n'..=b'z' | b'N'..=b'Z' => *c - 13,
                o => o,
            };
        }
        Ok(n)
    }
}
fn main() -> io::Result<()> {
    {
        let p = Pool::new(3);
        for i in 0..20 {
            p.run(move || {
                COUNT.fetch_add(i, Ordering::SeqCst);
            });
        }
    }
    println!("{}", COUNT.load(Ordering::SeqCst));
    let data = Arc::new(RwLock::new(vec![1, 2, 3]));
    let b = Arc::new(Barrier::new(3));
    let hs: Vec<_> = (0..3)
        .map(|i| {
            let d = data.clone();
            let b = b.clone();
            thread::Builder::new()
                .name(format!("w{}", i))
                .spawn(move || {
                    let s: i32 = d.read().unwrap().iter().sum();
                    b.wait();
                    d.write().unwrap().push(s * 0 + i);
                    INIT.call_once(|| READY.store(true, Ordering::Release));
                    thread::current().name().map(str::to_string)
                })
                .unwrap()
        })
        .collect();
    println!(
        "{:?}",
        hs.into_iter()
            .map(|h| h.join().unwrap())
            .collect::<Vec<_>>()
    );
    let mut v = data.read().unwrap().clone();
    v.sort();
    println!("{:?} {}", v, READY.load(Ordering::Acquire));
    let pair = Arc::new((Mutex::new(0), Condvar::new()));
    let p2 = Arc::clone(&pair);
    let t = thread::spawn(move || {
        for i in 1..=3 {
            *p2.0.lock().unwrap() = i;
            p2.1.notify_all();
            thread::sleep(Duration::from_millis(1));
        }
    });
    {
        let (m, c) = &*pair;
        let mut g = m.lock().unwrap();
        while *g < 3 {
            g = c.wait(g).unwrap();
        }
        println!("got {}", *g);
    }
    t.join().unwrap();
    ID.with(|v| v.borrow_mut().push(2));
    thread::spawn(|| ID.with(|v| println!("{:?}", v.borrow())))
        .join()
        .unwrap();
    ID.with(|v| println!("{:?}", v.borrow()));
    println!(
        "{} {} {} {}",
        describe(&5i32),
        describe(&"x".to_string()),
        describe(&"x"),
        describe(&1u8)
    );
    println!("{}", TypeId::of::<u8>() == TypeId::of::<i8>());
    let b: Box<dyn Any> = Box::new(7u64);
    println!("{:?}", b.downcast::<u64>().map(|x| *x + 1).ok());
    let mut s = String::new();
    Rot13(Cursor::new("Uryyb, jbeyq!\n")).read_to_string(&mut s)?;
    print!("{}", s);
    let r = BufReader::with_capacity(4, "one\ntwo\r\n\nlast".as_bytes());
    for (i, l) in r.lines().enumerate() {
        print!("{}:{:?} ", i, l?);
    }
    println!();
    let mut c = Cursor::new(Vec::new());
    {
        let mut w = BufWriter::new(&mut c);
        write!(w, "{:>4}", 7)?;
        w.write_all(b"abc")?;
        w.flush()?;
    }
    c.seek(SeekFrom::Start(3))?;
    let mut two = [0; 2];
    c.read_exact(&mut two)?;
    println!(
        "{:?} {:?}",
        two,
        c.read_exact(&mut [0; 9]).map_err(|e| e.kind())
    );
    let start = Instant::now();
    println!(
        "{} {:?}",
        start.elapsed() < Duration::from_secs(5),
        Duration::new(3, 5_000_000) * 2
    );
    let out = io::stdout();
    let mut l = out.lock();
    writeln!(l, "locked {:e}", 1234.5f64)?;
    l.write_all(b"bytes\n")?;
    let (tx, rx) = mpsc::sync_channel(1);
    let h = thread::spawn(move || {
        for i in 0..4 {
            tx.send(i).unwrap();
        }
    });
    println!(
        "{:?} {:?}",
        rx.iter().take(2).collect::<Vec<i32>>(),
        rx.recv()
    );
    drop(rx.recv());
    h.join().unwrap();
    println!("{:?}", rx.try_recv());
    Ok(())
}
