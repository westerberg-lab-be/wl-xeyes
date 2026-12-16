#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>

/// When a tracker that stopped is started again, and when it is not. **Welfare item 1** (the design, §7), with the pause that
/// wl-xcon builds. `docs/contracts/faults.md` says what is seen of it.
namespace xeyes {

/// Nothing here starts, ends or waits for anything itself, and time is what it is told: so every case can be tried.
/// `look` is asked again and again, every few hundredths of a second.
class Restarter {
 public:
  struct Limits {
    double still_s = 1;          ///< with no sample, once there was one, is a program that stands still, whatever it says
    double start_within_s = 10;  ///< it says that it lives, or it is taken to stand still as well
    double end_within_s = 2;     ///< one that stands still may end in order; after that it is ended at once
    double close_within_s = 30;  ///< the same for one that a person has end: its files are closed in that time
    int restarts = 3;            ///< so many by itself
    double within_s = 600;       ///< in this long
    double again_after_s = 1;    ///< the second waits so long, the third twice that; the first does not wait
  };

  /// The tracker, as a process of the system.
  class Program {
   public:
    virtual ~Program() = default;
    /// Starts one. Empty, or why that could not be.
    virtual std::string start(std::uint32_t restarts, const std::string& why, const std::string& who) = 0;
    /// How it ended, once the system says that it is gone, with all it held; nothing until then.
    virtual std::optional<std::string> gone() = 0;
    /// Asks it to end, or ends it.
    virtual void end(bool at_once) = 0;
    virtual std::int64_t alive_ns() const = 0;  ///< its last sign of life; 0: none yet
    virtual std::int64_t sent_ns() const = 0;   ///< its last sample; 0: none yet
  };

  enum class Is {
    running,     ///< it is there, and is to be asked itself
    restarting,  ///< none is there that can be asked, and one will be
    stopped,     ///< none will be until a person says so, or until one that cannot be ended is gone
    over,        ///< `stop` is done
  };

  Restarter(Program& program, Limits limits) : program_(program), limits_(limits) {}

  /// What is due at this time is done. **One is started only after the one before is gone**, so never two at once.
  void look(std::int64_t now_ns);
  /// A person's word, or wl-xcon's between two trials: ends the one that runs and starts another, or starts one after all.
  /// Not a fault; and after `stopped`, the faults before it are forgotten. Empty, or why not.
  std::string again(const std::string& who, std::int64_t now_ns);
  /// For good.
  void stop(std::int64_t now_ns);

  Is is() const noexcept;
  /// Why the last one stopped, in words; with `stopped`, why none is started. Empty: none ever stopped.
  const std::string& reason() const noexcept { return reason_; }
  /// How often one was started again.
  std::uint32_t restarts() const noexcept { return started_ == 0 ? 0 : started_ - 1; }
  /// Whether the first one ended before it said that it lived: it was started wrongly, and another would be too. None is.
  bool never_began() const noexcept { return never_began_; }

 private:
  enum class Step { before, up, ending, waiting, down, over };
  void fault(std::int64_t now, const std::string& why);
  void start(std::int64_t now);
  void end(std::int64_t now, double within_s);

  Program& program_;
  const Limits limits_;
  Step step_ = Step::before;
  std::string reason_, who_;
  std::uint32_t started_ = 0;
  bool planned_ = false, for_good_ = false, stuck_ = false, never_began_ = false, lived_ = false;
  std::int64_t looked_at_ = 0, fresh_at_ = 0;  // the last look, and since when a program's silence counts
  std::int64_t at_ = 0;                        // when this step began, or when the next start is due
  std::int64_t within_ = 0, killed_at_ = 0;
  std::deque<std::int64_t> faults_;
};

}  // namespace xeyes
