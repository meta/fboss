// Copyright 2021-present Facebook. All Rights Reserved.
#include "PollThread.h"
#include "TestUtils.h"

using namespace std::literals;
using namespace testing;
using namespace rackmon;

struct Tester {
  MOCK_METHOD0(do_stuff, void());
};

TEST(PollThreadTest, basic) {
  Tester test_obj;
  EXPECT_CALL(test_obj, do_stuff()).Times(Between(2, 3));
  PollThread<Tester> thr(&Tester::do_stuff, &test_obj, 1s);
  thr.start();
  // This is a polling function, so we need to sleep to check
  // if the poll happened in the given time.
  // sleep override
  std::this_thread::sleep_for(2s);
  thr.stop();
}

TEST(PollThreadTest, externalEvent) {
  Tester test_obj;
  EXPECT_CALL(test_obj, do_stuff()).Times(2);
  PollThread<Tester> thr(&Tester::do_stuff, &test_obj, 100s);
  thr.start();
  thr.tick();
  thr.stop();
}

struct BlockingTester {
  std::mutex m;
  std::condition_variable cv;
  int runs = 0;
  bool inFlight = false;
  bool release = false;
  // The first run after start-up blocks until released.
  void do_stuff() {
    std::unique_lock lk(m);
    if (++runs == 2) {
      inFlight = true;
      cv.notify_all();
      cv.wait(lk, [this]() { return release; });
    }
  }
};

TEST(PollThreadTest, tickWaitsForRunStartedAfterIt) {
  BlockingTester obj;
  PollThread<BlockingTester> thr(&BlockingTester::do_stuff, &obj, 100s);
  thr.start();
  // Start run 2 and wait until it is in flight.
  thr.tick(true);
  {
    std::unique_lock lk(obj.m);
    obj.cv.wait(lk, [&obj]() { return obj.inFlight; });
  }
  int runsAtReturn = 0;
  std::thread ticker([&]() {
    thr.tick();
    std::unique_lock lk(obj.m);
    runsAtReturn = obj.runs;
  });
  // Give the ticker time to request its tick while run 2 is in flight.
  // sleep override
  std::this_thread::sleep_for(100ms);
  {
    std::unique_lock lk(obj.m);
    obj.release = true;
    obj.cv.notify_all();
  }
  ticker.join();
  // Run 2 started before the tick was requested; only run 3 satisfies it.
  EXPECT_EQ(runsAtReturn, 3);
  thr.stop();
}
