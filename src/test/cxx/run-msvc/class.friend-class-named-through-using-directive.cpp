// [namespace.memdef]/3, [namespace.udir]/2: friend class Tracker; in a class
// of namespace outer, with a using-directive for a namespace of the class.
// Names of a namespace nested in outer appear as outer's own, so the friend
// is that class (llvm's SampleProfileLoaderBaseImpl and
// sampleprofutil::SampleCoverageTracker); a namespace beside outer appears
// in the namespace around both, which the lookup does not consider, so the
// friend declares outer's own class (clang's namespace.memdef/p3.cpp, test7c).
namespace outer {
class Loader;
namespace nested {
class Tracker {
public:
  int peek(const Loader &l) const;
};
}
using namespace nested;

class Loader {
  int secret = 41;
  friend class Tracker;

public:
  int open() const { return secret + 1; }
};
}

int outer::nested::Tracker::peek(const outer::Loader &l) const
{
  return l.secret;
}

// (the second case of the shared program, a namespace beside the class's, is left out: under Microsoft
// compatibility clang makes util::Tracker the friend there and rejects the program)
int main()
{
  outer::Loader l;
  outer::nested::Tracker t;
  return l.open() != 42 || t.peek(l) != 41;
}
