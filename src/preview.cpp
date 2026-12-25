#include "xgaze/preview.hpp"

#include <nlohmann/json.hpp>
#include <zmq.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "path.hpp"

namespace xgaze {
namespace {

using Json = nlohmann::ordered_json;

constexpr int kWaiting = 2;                 // messages on the way to a reader, beside what its socket holds
constexpr int kSocketBytes = 256 * 1024;    // so that a reader that comes back is not shown the past for long
constexpr std::int64_t kLookNs = 100'000'000;  // how often it looks who reads, with nothing to send

std::size_t index(Eye eye) { return eye == Eye::right ? 1 : 0; }

/// Newest only, from the finding thread to this one: `Newest` (path.hpp) with what was found.
class Out {
 public:
  explicit Out(std::size_t bytes) {
    for (Taken& one : all_) one.pixels.resize(bytes);
  }
  Taken& filling() noexcept { return all_[filling_]; }
  bool give() noexcept {
    const std::uint8_t was = between_.exchange(filling_ | kFresh, std::memory_order_acq_rel);
    filling_ = was & kWhich;
    return was & kFresh;
  }
  const Taken* take() noexcept {
    if (!(between_.load(std::memory_order_relaxed) & kFresh)) return nullptr;
    reading_ = between_.exchange(reading_, std::memory_order_acq_rel) & kWhich;
    return &all_[reading_];
  }

 private:
  static constexpr std::uint8_t kFresh = 4, kWhich = 3;
  std::array<Taken, 3> all_;
  std::uint8_t filling_ = 0, reading_ = 1;
  std::atomic<std::uint8_t> between_{2};
};

Json number(double value) { return std::isfinite(value) ? Json(value) : Json(nullptr); }
Json pair(const std::array<double, 2>& at) { return std::isfinite(at[0]) && std::isfinite(at[1]) ? Json{at[0], at[1]} : Json(nullptr); }

std::vector<std::uint8_t> smaller(const Taken& one, std::size_t by) {
  const std::size_t wide = one.header.width / by, high = one.header.height / by;
  std::vector<std::uint8_t> out(wide * high);
  for (std::size_t y = 0; y < high; ++y) {
    for (std::size_t x = 0; x < wide; ++x) {
      unsigned sum = 0;
      for (std::size_t row = 0; row < by; ++row) {
        const std::uint8_t* const from = one.pixels.data() + (y * by + row) * one.header.width + x * by;
        for (std::size_t k = 0; k < by; ++k) sum += from[k];
      }
      out[y * wide + x] = static_cast<std::uint8_t>((sum + by * by / 2) / (by * by));
    }
  }
  return out;
}

}  // namespace

struct Preview::Work {
  Work(const CameraFacts& camera, Options asked)
      : options(std::move(asked)),
        um_per_px(camera.um_per_px),
        out{Out(static_cast<std::size_t>(camera.width * camera.height)), Out(static_cast<std::size_t>(camera.width * camera.height))},
        size{static_cast<std::uint16_t>(camera.width), static_cast<std::uint16_t>(camera.height)} {
    if (!(options.per_second > 0 && options.per_second <= 100)) throw std::invalid_argument("0 to 100 pictures a second");
    if (options.shrink < 1 || options.shrink > 16) throw std::invalid_argument("pictures are shrunk 1 to 16 times");
    try {
      socket.set(zmq::sockopt::sndhwm, kWaiting);
      socket.set(zmq::sockopt::sndbuf, kSocketBytes);
      socket.set(zmq::sockopt::linger, 0);
      socket.set(zmq::sockopt::maxmsgsize, std::int64_t{256});  // a subscription is all that comes in
      socket.bind(options.address);
      bound = socket.get(zmq::sockopt::last_endpoint);
    } catch (const zmq::error_t& e) {
      throw std::invalid_argument(options.address + ": " + e.what());
    }
    every_ns = period(options.per_second);
    thread = std::thread([this] { run(); });
  }
  ~Work() {
    ending = true;
    wake.call();
    thread.join();
  }

  static std::int64_t period(double per_second) { return std::llround(1e9 / per_second); }

  void run() noexcept {
    if (options.at_thread_start) options.at_thread_start();
    while (!ending) {
      who_reads();
      for (Out& one : out) {
        const Taken* const taken = one.take();
        if (!taken) continue;
        const std::size_t eye = index(taken->header.eye);
        {
          const std::lock_guard hold(collecting);
          if (each) each(*taken);
        }
        const std::int64_t now = real_clock().now();
        if (now < next_picture[eye]) continue;
        next_picture[eye] = now + period(options.per_second) * 9 / 10;  // images do not come on the dot
        ++numbers[eye];  // also of one that nobody asked for, or that is dropped on the way
        for (const bool full : {false, true}) {
          if (readers[eye + (full ? 2 : 0)] > 0) publish(*taken, eye, full);
        }
      }
      wake.wait(kLookNs);
    }
  }

  /// Subscriptions come in as messages: 1 or 0, and the topic.
  void who_reads() noexcept {
    try {
      zmq::message_t said;
      while (socket.recv(said, zmq::recv_flags::dontwait)) {
        if (said.size() == 0) continue;
        const auto* const bytes = said.data<char>();
        const std::string_view topic(bytes + 1, said.size() - 1);
        for (std::size_t k = 0; k < std::size(kTopics); ++k) {
          if (kTopics[k].starts_with(topic)) readers[k] += bytes[0] == 1 ? 1 : readers[k] > 0 ? -1 : 0;
        }
      }
    } catch (const zmq::error_t&) {  // interrupted: next time
    }
  }

  void publish(const Taken& one, std::size_t eye, bool full) noexcept {
    try {
      const std::size_t by = full ? 1 : static_cast<std::size_t>(options.shrink);
      const Found& f = one.found;
      Json said{{"v", 1},
                {"eye", eye == 0 ? "left" : "right"},
                {"number", numbers[eye]},
                {"pulse", one.header.pulse},
                {"age_ms", static_cast<double>((options.clock ? *options.clock : real_clock()).now() - one.header.arrived_ns) / 1e6},
                {"width", one.header.width / by},
                {"height", one.header.height / by},
                {"shrink", by},
                {"um_per_px", um_per_px},
                {"fine_mark", static_cast<int>(one.said.fine_mark)},
                {"coarse_mark", static_cast<int>(one.said.coarse_mark)},
                {"found",
                 {{"pupil", pair(f.pupil)},
                  {"axes", pair(f.axes_px)},
                  {"angle_rad", number(f.angle_rad)},
                  {"p1", pair(f.p1)},
                  {"p4", pair(f.p4)},
                  {"lids_mm", pair({f.lid_upper_mm, f.lid_lower_mm})},
                  {"p1_dn", number(f.p1_height)},
                  {"p4_dn", number(f.p4_height)},
                  {"noise_dn", number(f.noise_dn)},
                  {"p4_snr", number(f.p4_height / f.noise_dn)},
                  {"p4_width_um", number(f.p4_sigma_px * um_per_px)}}},
                {"pixels", Json::binary(full ? one.pixels : smaller(one, by))}};
      const std::vector<std::uint8_t> bytes = Json::to_msgpack(said);
      socket.send(zmq::buffer(kTopics[eye + (full ? 2 : 0)]), zmq::send_flags::sndmore | zmq::send_flags::dontwait);
      socket.send(zmq::buffer(bytes), zmq::send_flags::dontwait);
    } catch (const std::exception&) {  // no memory, or a socket that is interrupted: the next one is in a fifth of a second
    }
  }

  const Options options;
  const double um_per_px;
  zmq::context_t context{1};
  zmq::socket_t socket{context, zmq::socket_type::xpub};
  std::string bound;

  // Between each finding thread and this class's.
  std::array<Out, 2> out;
  const std::array<std::uint16_t, 2> size;
  std::array<std::int64_t, 2> next{};  // the finding thread's: when the next copy is due, by the images' arrivals
  std::atomic<std::int64_t> every_ns{0};
  std::atomic<std::uint64_t> passed{0};
  Wake wake;

  std::mutex collecting;  // between this class's thread and whoever collects; no thread of the path's takes it
  std::function<void(const Taken&)> each;

  std::array<std::int64_t, 2> next_picture{};
  std::array<std::uint64_t, 2> numbers{};
  std::array<int, 4> readers{};
  std::atomic<bool> ending{false};
  std::thread thread;
};

Preview::Preview(const CameraFacts& camera, Options options) : work_(std::make_unique<Work>(camera, std::move(options))) {}
Preview::~Preview() = default;

void Preview::seen(const ImageHeader& header, std::span<const std::uint8_t> pixels, const Found& found,
                   const live::EyeSample& said) noexcept {
  Work& w = *work_;
  const std::size_t eye = index(header.eye);
  const std::int64_t every = w.every_ns.load(std::memory_order_relaxed);
  // Not due yet; but not for longer than one period, whatever the clock before was.
  if (header.arrived_ns < w.next[eye] && w.next[eye] - header.arrived_ns <= every) return;
  if (header.width != w.size[0] || header.height != w.size[1]) return;
  w.next[eye] = header.arrived_ns + every;
  Taken& to = w.out[eye].filling();
  std::copy(pixels.begin(), pixels.end(), to.pixels.begin());
  to.header = header, to.found = found, to.said = said;
  if (w.out[eye].give()) w.passed.fetch_add(1, std::memory_order_relaxed);
  w.wake.call();
}

void Preview::collect(double per_second, std::function<void(const Taken&)> each) {
  const std::lock_guard hold(work_->collecting);
  work_->each = std::move(each);
  work_->every_ns = std::min(Work::period(per_second), Work::period(work_->options.per_second));
}

void Preview::collect_no_more() noexcept {
  const std::lock_guard hold(work_->collecting);
  work_->each = nullptr;
  work_->every_ns = Work::period(work_->options.per_second);
}

std::string Preview::address() const { return work_->bound; }
std::uint64_t Preview::passed_over() const noexcept { return work_->passed; }

}  // namespace xgaze
