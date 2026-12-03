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

namespace util {
class Tracker {
public:
  int id() const { return 1; }
};
}

namespace second {
using namespace util;

class Loader {
  int secret = 7;
  friend class Tracker;

public:
  int open() const { return secret; }
};

// the class the friend declaration named: second's own
class Tracker {
public:
  int peek(const Loader &l) const { return l.secret; }
};
}

int main()
{
  outer::Loader l;
  outer::nested::Tracker t;
  second::Loader s;
  second::Tracker own;
  util::Tracker u;
  if (l.open() != 42 || s.open() != 7 || u.id() != 1)
    return 1;
  return own.peek(s) != 7;
}
