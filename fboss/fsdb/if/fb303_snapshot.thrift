package "facebook.com/fboss/fsdb"

namespace py3 neteng.fboss
namespace py neteng.fboss.fb303_snapshot
namespace py.asyncio neteng.fboss.asyncio.fb303_snapshot
namespace cpp2 facebook.fboss.fsdb
namespace go facebook.fboss.fb303_snapshot

enum Fb303ProcessStatus {
  DEAD = 0,
  STARTING = 1,
  ALIVE = 2,
  STOPPING = 3,
  STOPPED = 4,
  WARNING = 5,
}

struct Fb303ProcessSnapshot {
  1: bool answered;
  // Unset when the process does not implement getStatus().
  2: optional Fb303ProcessStatus status;
  3: optional i64 aliveSince;
  4: map<string, i64> counters;
  5: i64 pollTimeMs;
}

struct Fb303Snapshot {
  1: map<string, Fb303ProcessSnapshot> processes;
}
