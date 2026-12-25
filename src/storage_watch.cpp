#include "storage_watch.hpp"

#include <utility>

#include "xgaze/copy.hpp"
#include "xgaze/space.hpp"

namespace xgaze {

using namespace std::chrono_literals;

StorageWatch::StorageWatch(Options options) : options_(std::move(options)) {
  thread_ = std::thread([this] { run(); });
}

StorageWatch::~StorageWatch() {
  over_ = true;
  wake_.call();
  thread_.join();
}

StorageWatch::Seen StorageWatch::seen() const {
  const std::int64_t since = asked_at_ns_;
  const std::lock_guard hold(mutex_);
  Seen out = seen_;
  out.quiet_s = since == 0 ? 0 : static_cast<double>(real_clock().now() - since) / 1e9;
  return out;
}

bool StorageWatch::answers(std::chrono::milliseconds longest) {
  const std::uint64_t before = looks_;
  hurry_ = true;
  wake_.call();
  for (auto left = longest; looks_ == before; left -= 1ms) {
    if (left <= 0ms) return false;
    std::this_thread::sleep_for(1ms);
  }
  return true;
}

void StorageWatch::recording_to(const std::string& folder) {
  {
    const std::lock_guard hold(mutex_);
    recorded_ = folder;
    ++changes_;
  }
  wake_.call();
}

void StorageWatch::run() {
  if (options_.at_thread_start) options_.at_thread_start();
  while (!over_) {
    look();
    count();
    wake_.wait(static_cast<std::int64_t>(options_.look_s * 1e9));
  }
}

void StorageWatch::look() {
  hurry_ = false;
  asked_at_ns_ = real_clock().now();
  const auto free = options_.free_bytes ? options_.free_bytes(options_.root) : room_in(options_.root);
  asked_at_ns_ = 0;
  {
    const std::lock_guard hold(mutex_);
    seen_.looked = true, seen_.free_bytes = free;
  }
  ++looks_;
}

void StorageWatch::count() {
  std::string recorded;
  std::uint64_t change;
  {
    const std::lock_guard hold(mutex_);
    recorded = recorded_, change = changes_;
  }
  if (change == counted_ && ++looks_since_ < 10) return;
  std::optional<std::uint64_t> waiting;
  asked_at_ns_ = real_clock().now();
  try {
    waiting = waiting_to_be_copied(options_.root, recorded, [this] {
      if (over_) throw Over{};
      if (hurry_) look();
      asked_at_ns_ = real_clock().now();  // it answers, however much there is to count
    });
  } catch (const Over&) {
    return;
  }
  asked_at_ns_ = 0;
  const std::lock_guard hold(mutex_);
  seen_.waiting = waiting;
  counted_ = change, looks_since_ = 0;  // if a recording began or ended meanwhile, it is counted again at once
}

}  // namespace xgaze
