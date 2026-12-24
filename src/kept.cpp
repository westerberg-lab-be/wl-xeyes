#include "kept.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <new>
#include <stdexcept>
#include <utility>

namespace xgaze {
namespace {

static_assert(std::atomic<std::int64_t>::is_always_lock_free && std::atomic<std::uint64_t>::is_always_lock_free &&
              std::atomic<std::uint32_t>::is_always_lock_free);  // or two programs could not share them

template <std::size_t kRoom>
struct Words {
  std::array<char, kRoom> text{};
  void set(std::string_view is) noexcept {
    const std::size_t size = std::min(is.size(), kRoom - 1);
    std::copy_n(is.begin(), size, text.begin());
    text[size] = '\0';
  }
  // Not `set("")`: g++ 13 with the sanitizers then warns of a copy past the end of "", though it copies nothing.
  void clear() noexcept { text[0] = '\0'; }
  std::string get() const { return std::string(text.data(), strnlen(text.data(), kRoom)); }
};

}  // namespace

struct Kept::Block {
  static constexpr std::uint64_t kThis = 0x78'65'79'65'73'2D'6B'31;  // "xeyes-k1"
  std::uint64_t what = kThis;
  Signs signs;
  std::uint32_t restarts = 0;
  std::int64_t by = 0;
  Words<600> why, last;
  Words<80> who;
  struct Slot {
    std::atomic<std::uint64_t> number{0};  // 0: nothing whole is in it
    std::size_t bytes = 0;
    std::array<char, kMost> text;
  };
  std::array<Slot, 2> slots;

  const Slot* newest() const noexcept {
    const std::uint64_t a = slots[0].number.load(std::memory_order_acquire), b = slots[1].number.load(std::memory_order_acquire);
    return a == 0 && b == 0 ? nullptr : &slots[b > a];
  }
};

Kept::Kept(int fd, bool empty) : fd_(fd), block_(nullptr) {
  void* const at = mmap(nullptr, sizeof(Block), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (at == MAP_FAILED) {
    const int error = errno;
    close(fd);
    throw std::runtime_error(std::string("no memory to share: ") + std::strerror(error));
  }
  block_ = empty ? new (at) Block : std::launder(static_cast<Block*>(at));
}

Kept Kept::made() {
  const std::string name = "/xeyes-" + std::to_string(getpid());
  const int fd = shm_open(name.c_str(), O_RDWR | O_CREAT | O_EXCL, 0600);
  if (fd < 0) throw std::runtime_error(std::string("no memory to share: ") + std::strerror(errno));
  shm_unlink(name.c_str());  // whoever has it open keeps it, and nobody else can come by it
  if (ftruncate(fd, sizeof(Block)) != 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) {
    const int error = errno;
    close(fd);
    throw std::runtime_error(std::string("no memory to share: ") + std::strerror(error));
  }
  return Kept(fd, true);
}

Kept Kept::at(int fd) {
  struct stat is{};
  if (fstat(fd, &is) != 0 || is.st_size < static_cast<off_t>(sizeof(Block)) || fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) {
    throw std::runtime_error("--kept-by is xgaze-run's to give");
  }
  Kept out(fd, false);
  if (out.block_->what != Block::kThis) throw std::runtime_error("another version of xgaze-run started this");
  return out;
}

Kept::Kept(Kept&& other) noexcept : fd_(std::exchange(other.fd_, -1)), block_(std::exchange(other.block_, nullptr)) {}

Kept::~Kept() {
  if (block_) munmap(block_, sizeof(Block));
  if (fd_ >= 0) close(fd_);
}

Kept::Signs& Kept::signs() const noexcept { return block_->signs; }

void Kept::starting(const Start& start) noexcept {
  Signs& s = block_->signs;
  s.alive_ns = 0, s.sent_ns = 0, s.pulse = 0, s.port = 0;
  block_->restarts = start.restarts, block_->by = start.by;
  block_->why.set(start.why), block_->who.set(start.who), block_->last.clear();
}

Kept::Start Kept::start() const { return {block_->restarts, block_->why.get(), block_->who.get(), block_->by}; }

bool Kept::keep(std::string_view text) noexcept {
  if (text.size() > kMost) return false;
  const Block::Slot* const newest = block_->newest();
  const std::uint64_t number = newest ? newest->number.load(std::memory_order_relaxed) + 1 : 1;
  Block::Slot& to = block_->slots[newest == &block_->slots[0] ? 1 : 0];
  // Seen as empty before any of it is written over. A read-modify-write rather than a store and a fence: what follows cannot be
  // moved before its acquiring half, and the thread sanitizer follows that, where g++ refuses a fence under it.
  to.number.exchange(0, std::memory_order_seq_cst);
  std::copy(text.begin(), text.end(), to.text.begin());
  to.bytes = text.size();
  to.number.store(number, std::memory_order_release);
  return true;
}

std::optional<std::string> Kept::text() const {
  const Block::Slot* const newest = block_->newest();
  if (!newest || newest->bytes > kMost) return std::nullopt;
  return std::string(newest->text.data(), newest->bytes);
}

void Kept::last_words(std::string_view words) noexcept { block_->last.set(words); }
std::string Kept::last_words() const { return block_->last.get(); }

}  // namespace xgaze
