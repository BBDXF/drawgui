// Cross-thread wake/post stress through the C ABI: dg_wake(), dg_post_user_event()
// against a main thread blocked in dg_wait_events(). Portable (Linux + Windows).

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/resource.h>
#endif

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "dg_test_env.h"

namespace {

using Clock = std::chrono::steady_clock;

double cpu_seconds() {
#ifdef _WIN32
  FILETIME create{}, exit_t{}, kernel{}, user{};
  GetProcessTimes(GetCurrentProcess(), &create, &exit_t, &kernel, &user);
  auto to_s = [](FILETIME f) {
    ULARGE_INTEGER u;
    u.LowPart = f.dwLowDateTime;
    u.HighPart = f.dwHighDateTime;
    return static_cast<double>(u.QuadPart) / 1e7;
  };
  return to_s(kernel) + to_s(user);
#else
  rusage ru{};
  getrusage(RUSAGE_SELF, &ru);
  auto to_s = [](timeval t) { return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_usec) / 1e6; };
  return to_s(ru.ru_utime) + to_s(ru.ru_stime);
#endif
}

struct Env {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  Env() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "wake stress";
    opts.width = 120;
    opts.height = 80;
    opts.background_argb = 0xFF10141CU;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
    // Settle first paint so later waits really idle.
    dg_wait_events(app, 0);
    dg_wait_events(app, 0);
    drain();
  }
  ~Env() { dg_app_destroy(app); }
  Env(const Env&) = delete;
  Env& operator=(const Env&) = delete;

  // Pops all pending events, handing DG_EVENT_USER payloads to `fn`.
  template <class F>
  void drain(F&& fn) const {
    dg_event ev[256];
    for (;;) {
      const int32_t n = dg_poll_events(app, ev, 256);
      REQUIRE(n >= 0);
      if (n == 0) return;
      for (int32_t i = 0; i < n; ++i) {
        if (ev[i].kind == DG_EVENT_USER) {
          fn((static_cast<uint64_t>(static_cast<uint32_t>(ev[i].y)) << 32U) |
             static_cast<uint32_t>(ev[i].x));
        }
      }
    }
  }
  void drain() const {
    drain([](uint64_t) {});
  }
};

}  // namespace

TEST_CASE("wake stress: 4 producers at 20 Hz + wake hammer, no loss, per-thread order") {
  Env env;
  constexpr int kThreads = 4;
  constexpr int kPerThread = 80;  // 80 * 50 ms = 4 s
  std::atomic<bool> hammer_stop{false};
  std::atomic<bool> post_failed{false};
  std::atomic<long> wake_calls{0};
  std::vector<std::thread> producers;
  for (int t = 0; t < kThreads; ++t) {
    producers.emplace_back([&, t] {
      auto next = Clock::now();
      for (int seq = 0; seq < kPerThread; ++seq) {
        next += std::chrono::milliseconds(50);
        std::this_thread::sleep_until(next);
        const uint64_t payload = (static_cast<uint64_t>(t + 1) << 40U) | static_cast<uint64_t>(seq);
        if (dg_post_user_event(env.app, payload) != DG_ERR_OK) {
          post_failed = true;
        }
      }
    });
  }
  std::thread hammer([&] {
    while (!hammer_stop.load()) {
      dg_wake(env.app);
      wake_calls.fetch_add(1);
      std::this_thread::sleep_for(std::chrono::microseconds(100));  // ~10 kHz
    }
  });

  std::vector<int> next_seq(kThreads, 0);
  int received = 0;
  bool order_ok = true;
  const auto deadline = Clock::now() + std::chrono::seconds(30);
  long wakeups = 0;
  while (received < kThreads * kPerThread && Clock::now() < deadline) {
    REQUIRE(dg_wait_events(env.app, 1000) >= 0);
    ++wakeups;
    env.drain([&](uint64_t p) {
      const int ti = static_cast<int>(p >> 40U) - 1;
      const int seq = static_cast<int>(p & 0xFFFFFFFFFFULL);
      if (ti < 0 || ti >= kThreads || seq != next_seq[static_cast<std::size_t>(ti)]) {
        order_ok = false;
        return;
      }
      ++next_seq[static_cast<std::size_t>(ti)];
      ++received;
    });
  }
  hammer_stop = true;
  hammer.join();
  for (auto& th : producers) th.join();
  // Late stragglers posted just before join.
  dg_wait_events(env.app, 0);
  env.drain([&](uint64_t) { ++received; });
  std::printf("[wake_stress] received=%d/%d wake_calls=%ld main_wakeups=%ld\n", received,
              kThreads * kPerThread, wake_calls.load(), wakeups);
  CHECK(!post_failed.load());
  CHECK(order_ok);
  CHECK(received == kThreads * kPerThread);
}

TEST_CASE("wake stress: idle dg_wait_events blocks, CPU is low") {
  Env env;
  // Warm-up: lazy first-paint work must not count as idle cost.
  for (int i = 0; i < 3; ++i) { dg_wait_events(env.app, 100); env.drain(); }
  const double cpu0 = cpu_seconds();
  const auto t0 = Clock::now();
  int returns = 0;
  while (Clock::now() - t0 < std::chrono::seconds(2)) {
    dg_wait_events(env.app, 500);
    env.drain();
    ++returns;
  }
  const double wall = std::chrono::duration<double>(Clock::now() - t0).count();
  const double cpu = cpu_seconds() - cpu0;
  std::printf("[idle] wall=%.3fs cpu=%.4fs (%.2f%% of a core) returns=%d\n", wall, cpu,
              100.0 * cpu / wall, returns);
  CHECK(cpu / wall < 0.08);  // dummy driver: SDL polls with 1 ms sleeps (~3.5%); real drivers block
  CHECK(returns <= 8);  // 500 ms timeout -> ~4; a busy loop would be thousands
}

TEST_CASE("wake stress: single 20 Hz producer, CPU stays low") {
  Env env;
  std::atomic<bool> stop{false};
  std::atomic<int> posted{0};
  std::thread prod([&] {
    auto next = Clock::now();
    while (!stop.load()) {
      next += std::chrono::milliseconds(50);
      std::this_thread::sleep_until(next);
      dg_post_user_event(env.app, static_cast<uint64_t>(posted.fetch_add(1)));
    }
  });
  const double cpu0 = cpu_seconds();
  const auto t0 = Clock::now();
  int received = 0;
  while (Clock::now() - t0 < std::chrono::seconds(3)) {
    dg_wait_events(env.app, 1000);
    env.drain([&](uint64_t) { ++received; });
  }
  const double wall = std::chrono::duration<double>(Clock::now() - t0).count();
  const double cpu = cpu_seconds() - cpu0;
  stop = true;
  prod.join();
  dg_wait_events(env.app, 0);
  env.drain([&](uint64_t) { ++received; });
  std::printf("[20hz] wall=%.3fs cpu=%.4fs (%.2f%% of a core) posted=%d received=%d\n", wall, cpu,
              100.0 * cpu / wall, posted.load(), received);
  CHECK(cpu / wall < 0.08);  // dummy driver: SDL polls with 1 ms sleeps (~3.5%); real drivers block
  CHECK(received == posted.load());
}
