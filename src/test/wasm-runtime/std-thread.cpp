/* libc++'s threads over emscripten's, compiled by v++ (no object of clang's:
   the suite compiles this one): threads, a mutex, a condition variable, a
   guarded static, thread-locals with a constant and with a dynamic
   initializer, whose destructors run as each thread ends. */
#include <thread>
#include <mutex>
#include <atomic>
#include <condition_variable>
#include <vector>
#include <cstdio>
thread_local int mine = 7;
struct D { int n; D():n(1){} ~D(); };
std::atomic<int> dtors, total;
D::~D(){ dtors += n; }
thread_local D d;
std::mutex m; std::condition_variable cv; int ready;
int &once(){ static int x = (total += 1000, 5); return x; }
int main(){
  std::vector<std::thread> v; long sum = 0;
  for(int i=0;i<8;i++) v.emplace_back([&,i]{ mine += i; d.n += 1; once(); for(int k=0;k<1000;k++){ std::lock_guard g(m); sum += mine; } total++; { std::lock_guard g(m); ready++; } cv.notify_one(); });
  { std::unique_lock l(m); cv.wait(l,[]{return ready==8;}); }
  for(auto &t:v) t.join();
  printf("%ld %d %d %d\n", sum, (int)total, (int)dtors, mine);
}
