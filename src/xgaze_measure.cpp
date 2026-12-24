// xgaze-measure: both ends of the cable, for tools/measure_clock.py, measure_path.py and measure_transport.py; and a session written
// at full rate, for tools/measure_write.py.
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <zmq.hpp>

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "bytes.hpp"
#include "udp.hpp"
#include "xgaze/clock.hpp"
#include "xgaze/record.hpp"
#include "xgaze/setup.hpp"
#include "xgaze/track.hpp"

namespace {

using namespace std::chrono_literals;
using xgaze::ByteReader;
using xgaze::ByteWriter;

constexpr const char* kUsage =
    "xgaze-measure rig   --at HOST:PORT\n"
    "    The rig's end, until SIGINT: answers time messages from this PC's monotonic clock, says when each sample\n"
    "    came, and sends every other message back as it is. At the same port of TCP, by ZeroMQ, sends all back.\n"
    "xgaze-measure clock --rig HOST:PORT --seconds N\n"
    "    Asks the time ten times a second. A row for each answer: the four times, then what the answers before it\n"
    "    said of the rig's clock at that moment (its time, the error, trusted 0 or 1).\n"
    "xgaze-measure path  --rig HOST:PORT --seconds N --settings FILE --left FILE --right FILE\n"
    "    The tracker, on two raw videos in memory, sending to the rig. A row for each sample the rig said it got: pulse;\n"
    "    ns from the image in memory until there; ns from both eyes measured until there; the rig's clock's error.\n"
    "xgaze-measure udp   --rig HOST:PORT --messages N --bytes N\n"
    "    There and back, one at a time, 1000 a second. A row for each that came back: ns.\n"
    "xgaze-measure write --seconds N --settings FILE --left FILE --right FILE --session FOLDER --storage FOLDER\n"
    "                    --file-seconds N --reuse yes|no\n"
    "    The tracker and its recorder, on two raw videos in memory, writing a session. A row a second: images given, and lost, by each\n"
    "    eye, and rows lost. With --reuse yes each finished video file is looked through and then emptied, so that a long run fits on a\n"
    "    small drive.\n"
    "xgaze-measure zmq   --rig HOST:PORT --messages N --bytes N\n"
    "    The same by ZeroMQ over TCP.\n"
    "\n"
    "Rows go to stdout, what was lost to stderr.\n";

constexpr std::array kReceipt{std::byte{'X'}, std::byte{'E'}, std::byte{'R'}, std::byte{'C'}};
constexpr std::size_t kReceiptBytes = 40;

volatile std::sig_atomic_t asked_to_stop = 0;

std::int64_t now() { return xgaze::real_clock().now(); }

/// Whether something is there to read within so long.
bool there(int socket, std::int64_t longest_ns) {
  pollfd one{socket, POLLIN, 0};
  return poll(&one, 1, static_cast<int>(std::clamp<std::int64_t>(longest_ns / 1'000'000 + 1, 0, 1'000))) > 0;
}

/// Sends every message back as it came, by ZeroMQ. The thread ends with it.
class Mirror {
 public:
  explicit Mirror(const std::string& at) {
    socket_.set(zmq::sockopt::linger, 0);
    socket_.bind("tcp://" + at);
    thread_ = std::thread([this] {
      zmq::message_t part;
      while (!over_) {
        zmq::pollitem_t in{socket_, 0, ZMQ_POLLIN, 0};
        try {
          if (zmq::poll(&in, 1, 100ms) == 0) continue;
          bool more = true;
          while (more) {
            if (!socket_.recv(part)) break;
            more = part.more();
            socket_.send(part, more ? zmq::send_flags::sndmore : zmq::send_flags::none);
          }
        } catch (const zmq::error_t&) {  // a signal: look whether it is over
        }
      }
    });
  }
  ~Mirror() {
    over_ = true;
    thread_.join();
  }

 private:
  zmq::context_t context_{1};
  zmq::socket_t socket_{context_, zmq::socket_type::router};
  std::atomic<bool> over_{false};
  std::thread thread_;
};

int rig(const std::string& at) {
  const std::size_t colon = at.rfind(':');
  if (colon == std::string::npos) throw std::invalid_argument(at + ": not HOST:PORT");
  addrinfo wanted{};
  wanted.ai_family = AF_INET;
  wanted.ai_socktype = SOCK_DGRAM;
  wanted.ai_flags = AI_PASSIVE;
  addrinfo* found = nullptr;
  if (getaddrinfo(at.substr(0, colon).c_str(), at.substr(colon + 1).c_str(), &wanted, &found) != 0) {
    throw std::invalid_argument(at + ": no address of this PC");
  }
  const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> owner(found, freeaddrinfo);
  const xgaze::Descriptor end(socket(AF_INET, SOCK_DGRAM, 0));
  if (!end || bind(end.get(), found->ai_addr, found->ai_addrlen) != 0) throw std::invalid_argument(at + ": cannot be listened at");
  sockaddr_in own{};
  socklen_t own_size = sizeof own;
  getsockname(end.get(), reinterpret_cast<sockaddr*>(&own), &own_size);
  const Mirror mirror(at.substr(0, colon) + ":" + std::to_string(ntohs(own.sin_port)));
  std::printf("listening at port %d\n", ntohs(own.sin_port));
  std::fflush(stdout);

  std::vector<std::byte> bytes(65'536);
  while (!asked_to_stop) {
    if (!there(end.get(), 100'000'000)) continue;
    sockaddr_in from{};
    socklen_t size = sizeof from;
    const ssize_t got = recvfrom(end.get(), bytes.data(), bytes.size(), 0, reinterpret_cast<sockaddr*>(&from), &size);
    const std::int64_t came = now();
    if (got < 0) continue;
    const auto data = std::span(bytes).first(static_cast<std::size_t>(got));
    const auto back = [&](std::span<const std::byte> what) {
      [[maybe_unused]] const ssize_t sent = sendto(end.get(), what.data(), what.size(), 0, reinterpret_cast<const sockaddr*>(&from), size);
    };
    if (auto question = xgaze::unpack_time(data)) {
      question->received = came;
      question->answered = now();
      back(pack(*question));
    } else if (const auto message = xgaze::live::unpack(data)) {
      const xgaze::live::Sample& sample = message->samples[0];
      std::array<std::byte, kReceiptBytes> receipt{};
      ByteWriter to(receipt.data());
      to.put(kReceipt);
      to.put(std::uint32_t{sample.flags});
      to.put(sample.pulse);
      to.put(sample.mid_ns);
      to.put(came);
      to.put(std::int64_t{sample.error_ns});
      back(receipt);
    } else {
      back(data);
    }
  }
  return 0;
}

int clock(const std::string& rig, double seconds) {
  const xgaze::Descriptor end(xgaze::connected_udp(rig));
  xgaze::ClockPair clocks;
  std::uint32_t sequence = 0, lost = 0;
  std::array<std::byte, 64> bytes;
  const std::int64_t start = now();
  for (std::int64_t next = start; !asked_to_stop && static_cast<double>(next - start) < seconds * 1e9; next += 100'000'000) {
    xgaze::real_clock().wait_until(next);
    const xgaze::TimeMessage question{++sequence, now(), 0, 0};
    const auto packed = pack(question);
    [[maybe_unused]] const ssize_t sent = send(end.get(), packed.data(), packed.size(), 0);
    bool answered = false;
    while (!answered && now() < next + 90'000'000) {
      if (!there(end.get(), next + 90'000'000 - now())) continue;
      const ssize_t got = recv(end.get(), bytes.data(), bytes.size(), MSG_DONTWAIT);
      const std::int64_t t3 = now();
      const auto answer = got < 0 ? std::nullopt : xgaze::unpack_time(std::span(bytes).first(static_cast<std::size_t>(got)));
      if (!answer || answer->sequence != sequence) continue;
      answered = true;
      const xgaze::RigTime said = clocks.rig_time(t3);
      std::printf("%" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %d\n", answer->sent, answer->received,
                  answer->answered, t3, said.ns, said.error_ns, said.trusted);
      clocks.offer(answer->sent, answer->received, answer->answered, t3);
    }
    lost += !answered;
  }
  std::fprintf(stderr, "asked %u, no answer within 90 ms to %u\n", sequence, lost);
  return 0;
}

std::vector<std::vector<std::uint8_t>> all_images(const std::string& path, const xgaze::CameraFacts& facts) {
  xgaze::FileCamera file(path, false, facts);
  file.open();
  file.arm();
  std::vector<std::vector<std::uint8_t>> images;
  while (std::visit(xgaze::Answers{[&](const xgaze::Image& image) {
                                     images.emplace_back(image.pixels.begin(), image.pixels.end());
                                     return true;
                                   },
                                   [&](const xgaze::Broken& broken) -> bool { throw xgaze::CameraError(path + ": " + std::string(broken.why)); },
                                   [](const xgaze::Waited&) { return false; }, [](const xgaze::Lost&) { return false; },
                                   [](const xgaze::Ended&) { return false; }},
                    file.next(0ns))) {
  }
  return images;
}

int path(const std::string& rig, double seconds, const std::string& settings, const std::array<std::string, 2>& videos) {
  const xgaze::Setup setup = xgaze::load_setup(settings);
  const double rate_hz = setup.eyes[0].camera.rate_hz;
  const auto images = static_cast<std::uint64_t>(std::llround(seconds * rate_hz));
  const std::int64_t exposure = std::llround(setup.eyes[0].camera.exposure_ms * 1e6);

  /// Each pulse's times, ours: both images in memory, both eyes measured.
  struct Times {
    std::atomic<std::int64_t> arrived{0}, ready{0};
  };
  std::vector<Times> times(images);
  std::array<xgaze::TrackedEye, 2> eyes;
  for (std::size_t k = 0; k < 2; ++k) {
    xgaze::CameraFacts facts = setup.eyes[k].camera;
    facts.image_delay = xgaze::ImageDelay{0, 0};  // simulated: there the moment its exposure ends
    eyes[k] = {std::make_unique<xgaze::SimCamera>(facts, all_images(videos[k], facts), rate_hz, xgaze::Faults{.die_at = images}), setup.eyes[k].find,
               setup.eyes[k].judge};
  }
  const int cable = xgaze::connected_udp(rig);  // the sender's
  const xgaze::Descriptor receipts(dup(cable));
  xgaze::RigClock rig_clock(rig);
  const auto latest = [](std::atomic<std::int64_t>& at, std::int64_t ns) {
    std::int64_t was = at.load();
    while (was < ns && !at.compare_exchange_weak(was, ns)) {
    }
  };
  xgaze::Tracker tracker(std::move(eyes[0]), std::move(eyes[1]), std::make_unique<xgaze::Sender>(cable, xgaze::live::Message{}), 1,
                         {.rig_time = &rig_clock.map(), .after_finding = [&](const xgaze::ImageHeader& header) {
                            latest(times[header.pulse].arrived, header.arrived_ns);
                            latest(times[header.pulse].ready, now());
                          }});

  struct Row {
    std::uint64_t pulse;
    std::int64_t from_image, from_ready, error;
  };
  std::vector<Row> rows;
  rows.reserve(images);
  std::uint64_t came = 0, no_promise = 0;
  std::atomic<bool> over{false};
  std::thread reading([&] {
    std::array<std::byte, kReceiptBytes> bytes;
    while (!over) {
      if (!there(receipts.get(), 100'000'000)) continue;
      if (recv(receipts.get(), bytes.data(), bytes.size(), MSG_DONTWAIT) != static_cast<ssize_t>(kReceiptBytes)) continue;
      ByteReader from(bytes.data());
      auto magic = kReceipt;
      std::uint32_t flags = 0;
      std::uint64_t pulse = 0;
      std::int64_t mid = 0, received = 0, error = 0;
      from.get(magic), from.get(flags), from.get(pulse), from.get(mid), from.get(received), from.get(error);
      if (magic != kReceipt || pulse >= images) continue;
      ++came;
      if (!(flags & xgaze::live::kClockTrusted)) {
        ++no_promise;
        continue;
      }
      const std::int64_t in_memory = mid + exposure / 2;  // the rig's clock: a simulated image is there as its exposure ends
      rows.push_back({pulse, received - in_memory, received - in_memory - (times[pulse].ready - times[pulse].arrived), error});
    }
  });
  rig_clock.start();
  tracker.start();
  while (!tracker.wait(100ms)) {
    if (asked_to_stop) tracker.stop();
  }
  std::this_thread::sleep_for(300ms);  // the last receipts
  over = true;
  reading.join();
  rig_clock.stop();
  for (const Row& row : rows) {
    std::printf("%" PRIu64 " %" PRId64 " %" PRId64 " %" PRId64 "\n", row.pulse, row.from_image, row.from_ready, row.error);
  }
  const auto counts = tracker.counts();
  std::fprintf(stderr, "samples sent %" PRIu64 ", receipts %" PRIu64 ", before the rig's time was trusted %" PRIu64 ", images too late %" PRIu64 " and %" PRIu64 "\n",
               counts.send.sent, came, no_promise, counts.eyes[0].late, counts.eyes[1].late);
  return 0;
}

/// Looks through a session's finished video files, and counts what is in them: each whole image once, by the camera's own number.
class Found {
 public:
  Found(std::filesystem::path video, std::size_t record, std::uint64_t images, bool reuse)
      : video_(std::move(video)), record_(record), reuse_(reuse), seen_{std::vector<bool>(images), std::vector<bool>(images)} {}

  /// The files whose description has come since.
  void look() {
    for (const auto& one : std::filesystem::directory_iterator(video_)) {
      if (one.path().extension() != ".json" || !looked_.insert(one.path()).second) continue;
      const std::filesystem::path video = std::filesystem::path(one.path()).replace_extension(".ximg");
      const std::size_t eye = video.filename().string().starts_with("left") ? 0 : 1;
      const xgaze::Descriptor file(open(video.c_str(), O_RDWR));
      struct stat is{};
      if (!file || fstat(file.get(), &is) != 0) throw std::runtime_error(video.string() + " cannot be opened");
      std::array<std::byte, xgaze::kImageHeaderBytes> head;
      const auto size = static_cast<std::size_t>(is.st_size);
      wrong_ += size % record_ != 0;
      for (std::size_t at = 0; at + record_ <= size; at += record_) {
        const bool read = pread(file.get(), head.data(), head.size(), static_cast<off_t>(at)) == static_cast<ssize_t>(head.size());
        const auto header = read ? xgaze::unpack_image_header(head) : std::nullopt;
        if (header && header->pulse < seen_[eye].size() && !seen_[eye][header->pulse]) {
          seen_[eye][header->pulse] = true;
          ++found[eye];
        } else {
          ++wrong_;
        }
      }
      if (!reuse_) {
        kept_.push_back(video);
        continue;
      }
      // First to the drive: what is emptied while it is still in memory was never written, and a slow drive would pass for a fast one.
      push(file.get(), video);
      // Not removed: the recorder counts a file that is gone as lost, as it should.
      if (ftruncate(file.get(), 0) != 0) throw std::runtime_error(video.string() + " cannot be emptied");
    }
  }

  /// Waits until the files that were kept are on the drive.
  void push_kept() {
    for (const auto& video : kept_) push(xgaze::Descriptor(open(video.c_str(), O_RDWR)).get(), video);
    kept_.clear();
  }

  std::uint64_t wrong() const noexcept { return wrong_; }
  std::array<std::uint64_t, 2> found{};

 private:
  static void push(int file, const std::filesystem::path& video) {
    if (fsync(file) != 0) throw std::runtime_error(video.string() + " cannot be pushed to the drive");
  }

  const std::filesystem::path video_;
  const std::size_t record_;
  const bool reuse_;
  std::array<std::vector<bool>, 2> seen_;
  std::set<std::filesystem::path> looked_;
  std::vector<std::filesystem::path> kept_;
  std::uint64_t wrong_ = 0;
};

int write(double seconds, const std::string& settings, const std::array<std::string, 2>& videos, const std::string& session, const std::string& storage,
          double file_seconds, bool reuse) {
  const xgaze::Setup setup = xgaze::load_setup(settings);
  const double rate_hz = setup.eyes[0].camera.rate_hz;
  const auto images = static_cast<std::uint64_t>(std::llround(seconds * rate_hz));
  std::array<xgaze::TrackedEye, 2> eyes;
  for (std::size_t k = 0; k < 2; ++k) {
    xgaze::CameraFacts facts = setup.eyes[k].camera;
    facts.image_delay = xgaze::ImageDelay{0, 0};
    eyes[k] = {std::make_unique<xgaze::SimCamera>(facts, all_images(videos[k], facts), rate_hz, xgaze::Faults{.die_at = images}), setup.eyes[k].find,
               setup.eyes[k].judge};
  }
  const auto& camera = setup.eyes[0].camera;
  const std::size_t record =
      xgaze::kImageHeaderBytes + xgaze::pixel_bytes(static_cast<std::uint16_t>(camera.width), static_cast<std::uint16_t>(camera.height), camera.pixel_format);
  xgaze::RecordLimits limits;
  limits.minute_s = file_seconds;
  xgaze::Recorder recorder({session, "storage", storage, "written"}, setup, xgaze::Keep::full, limits);
  Found files(std::filesystem::path(storage) / "written" / std::to_string(recorder.number()) / "video", record, images, reuse);
  std::array<int, 2> ends{};
  if (socketpair(AF_UNIX, SOCK_DGRAM, 0, ends.data()) != 0) throw std::runtime_error("no sockets");
  const xgaze::Descriptor nobody_reads(ends[1]);  // what is sent has its place here until that is full, and is counted then
  const std::int64_t start = now();
  std::int64_t over = 0;
  {
    xgaze::Tracker tracker(std::move(eyes[0]), std::move(eyes[1]), std::make_unique<xgaze::Sender>(ends[0], xgaze::live::Message{}), 1,
                           {.recorder = &recorder});
    tracker.start();
    std::int64_t second = 0;
    for (bool ended = false; !ended;) {
      ended = tracker.wait(100ms);
      if (asked_to_stop) tracker.stop();
      files.look();
      if (const std::int64_t at = (now() - start) / 1'000'000'000; at > second || ended) {
        second = at;
        const auto given = tracker.counts().eyes;
        const auto c = recorder.counts();
        std::printf("%" PRId64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n", at, given[0].images, given[1].images, c.eyes[0].lost,
                    c.eyes[1].lost, c.rows_lost);
        std::fflush(stdout);
      }
    }
    recorder.close();
    while (!recorder.wait(1s)) files.look();
    over = now();
    files.look();
    files.push_kept();
    const std::int64_t later = now() - over;
    const auto given = tracker.counts().eyes;
    const auto c = recorder.counts();
    const std::uint64_t written = c.eyes[0].images + c.eyes[1].images, found = files.found[0] + files.found[1], lost = c.eyes[0].lost + c.eyes[1].lost;
    const std::uint64_t all = given[0].images + given[1].images;
    const bool good = found == written && files.wrong() == 0 && all == written + lost;
    std::fprintf(stderr,
                 "given %" PRIu64 ", written %" PRIu64 ", lost %" PRIu64 ", found in the files %" PRIu64 ", wrong in them %" PRIu64
                 ", rows %" PRIu64 ", rows lost %" PRIu64 ", patches lost %" PRIu64 ", closed %s, together %.3f GB in %.3f s, the last of it on the drive %.3f s later: the count is %s\n",
                 all, written, lost, found, files.wrong(), c.rows, c.rows_lost, c.patches_lost, recorder.closed() ? "yes" : "no",
                 static_cast<double>(written * record) / 1e9, static_cast<double>(over - start) / 1e9, static_cast<double>(later) / 1e9, good ? "true" : "NOT true");
    return good ? 0 : 1;
  }
}

/// `send(bytes)` sends one; `receive(back, longest_ns)` gives the size of what came, or nothing.
template <class Send, class Receive>
int there_and_back(std::uint64_t messages, std::size_t size, Send send, Receive receive) {
  if (size < 8 || size > 1'400) throw std::invalid_argument("--bytes is not 8 to 1400");
  std::vector<std::byte> bytes(size), back(size + 1);
  std::uint64_t lost = 0;
  std::int64_t next = now();
  for (std::uint64_t k = 1; k <= messages && !asked_to_stop; ++k, next = std::max(next + 1'000'000, now())) {
    xgaze::real_clock().wait_until(next);
    ByteWriter(bytes.data()).put(k);
    const std::int64_t start = now();
    send(bytes);
    std::optional<std::int64_t> took;
    while (!took && now() < start + 100'000'000) {
      const std::optional<std::size_t> got = receive(back);
      const std::int64_t came = now();
      std::uint64_t which = 0;
      if (got == size) ByteReader(back.data()).get(which);
      if (which == k) took = came - start;
    }
    if (took) {
      std::printf("%" PRId64 "\n", *took);
    } else {
      ++lost;
    }
  }
  std::fprintf(stderr, "messages %" PRIu64 ", not back within 100 ms %" PRIu64 "\n", messages, lost);
  return 0;
}

int by_udp(const std::string& rig, std::uint64_t messages, std::size_t size) {
  const xgaze::Descriptor end(xgaze::connected_udp(rig));
  return there_and_back(
      messages, size, [&](std::span<const std::byte> bytes) { [[maybe_unused]] const ssize_t sent = send(end.get(), bytes.data(), bytes.size(), 0); },
      [&](std::span<std::byte> back) -> std::optional<std::size_t> {
        if (!there(end.get(), 10'000'000)) return std::nullopt;
        const ssize_t got = recv(end.get(), back.data(), back.size(), MSG_DONTWAIT);
        return got < 0 ? std::nullopt : std::optional(static_cast<std::size_t>(got));
      });
}

int by_zeromq(const std::string& rig, std::uint64_t messages, std::size_t size) {
  zmq::context_t context{1};
  zmq::socket_t end{context, zmq::socket_type::dealer};
  end.set(zmq::sockopt::linger, 0);
  end.connect("tcp://" + rig);
  return there_and_back(
      messages, size, [&](std::span<const std::byte> bytes) { end.send(zmq::buffer(bytes.data(), bytes.size()), zmq::send_flags::dontwait); },
      [&](std::span<std::byte> back) -> std::optional<std::size_t> {
        zmq::pollitem_t in{end, 0, ZMQ_POLLIN, 0};
        if (zmq::poll(&in, 1, 10ms) == 0) return std::nullopt;
        const auto got = end.recv(zmq::buffer(back.data(), back.size()), zmq::recv_flags::dontwait);
        return got ? std::optional(got->size) : std::nullopt;
      });
}

int run(std::span<char*> args) {
  std::signal(SIGINT, [](int) { asked_to_stop = 1; });
  std::signal(SIGTERM, [](int) { asked_to_stop = 1; });
  const std::string what = args.size() > 1 ? args[1] : "";
  const std::map<std::string, std::vector<std::string>> all{{"rig", {"--at"}},
                                                            {"clock", {"--rig", "--seconds"}},
                                                            {"path", {"--rig", "--seconds", "--settings", "--left", "--right"}},
                                                            {"udp", {"--rig", "--messages", "--bytes"}},
                                                            {"write", {"--seconds", "--settings", "--left", "--right", "--session", "--storage", "--file-seconds", "--reuse"}},
                                                            {"zmq", {"--rig", "--messages", "--bytes"}}};
  std::map<std::string, std::string> given;
  for (std::size_t k = 2; k + 1 < args.size(); k += 2) given[args[k]] = args[k + 1];
  const auto wanted = all.find(what);
  const bool whole = wanted != all.end() && args.size() == 2 + 2 * wanted->second.size() &&
                     std::all_of(wanted->second.begin(), wanted->second.end(), [&](const std::string& name) { return given.contains(name); });
  if (!whole) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  if (what == "rig") return rig(given["--at"]);
  if (what == "clock") return clock(given["--rig"], std::stod(given["--seconds"]));
  if (what == "write") {
    return write(std::stod(given["--seconds"]), given["--settings"], {given["--left"], given["--right"]}, given["--session"], given["--storage"],
                 std::stod(given["--file-seconds"]), given["--reuse"] == "yes");
  }
  if (what == "udp") return by_udp(given["--rig"], std::stoull(given["--messages"]), std::stoul(given["--bytes"]));
  if (what == "zmq") return by_zeromq(given["--rig"], std::stoull(given["--messages"]), std::stoul(given["--bytes"]));
  return path(given["--rig"], std::stod(given["--seconds"]), given["--settings"], {given["--left"], given["--right"]});
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(std::span(argv, static_cast<std::size_t>(argc)));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "xgaze-measure: %s\n", e.what());
    return 1;
  }
}
