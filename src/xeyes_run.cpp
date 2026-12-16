// xeyes-run: starts xeyes-track, watches it, and starts it again when it stopped. docs/contracts/faults.md.
//
// **It dies of nothing that a tracker dies of:** it has no camera, opens no file, and asks no drive; and it starts a tracker
// only after the system has said that the one before is gone.
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <nlohmann/json.hpp>
#include <zmq.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "control_asked.hpp"
#include "control_socket.hpp"
#include "kept.hpp"
#include "restarter.hpp"
#include "xeyes/camera.hpp"

extern char** environ;  // NOLINT: the system's own name

namespace {

using namespace std::chrono_literals;
using xeyes::Json;
using xeyes::Kept;
using xeyes::Restarter;

constexpr const char* kUsage =
    "xeyes-run [--still S] [--start-within S] [--end-within S] [--close-within S] [--restarts N] [--within MINUTES]\n"
    "          [--again-after S] [--answer-within S] [--program PATH] -- WHAT XEYES-TRACK TAKES\n"
    "\n"
    "Starts xeyes-track with what comes after --, and starts it again when it stopped or stands still, with the settings, the\n"
    "session and the lamp's level it had; the session goes on in files of its own (docs/contracts/faults.md). It answers the\n"
    "console itself, at the --control HOST:PORT that has to be among what comes after --, and hands on what the tracker is asked.\n"
    "\n"
    "--still         no sample for so many seconds, after the first, is a tracker that stands still; 1\n"
    "--start-within  and so is one that gives no sign of life for so long before its first sample; 10\n"
    "--end-within    how long one that stands still may take to end, before it is ended at once; 2\n"
    "--close-within  the same where a person has it end, so that its files are closed; 30\n"
    "--restarts      how often it is started again by itself, at most; 3\n"
    "--within        in how many minutes. After that it stays down until a person says \"restart\"; 10\n"
    "--again-after   how long the second start waits; the third waits twice that, the first not at all; 1\n"
    "--answer-within a question that the tracker leaves unanswered for so long is answered here, in its place; 5\n"
    "--program       the tracker; left out, the xeyes-track beside this program\n"
    "\n"
    "It runs until SIGINT or SIGTERM, and ends the tracker first. A second one ends the tracker at once.\n";

volatile std::sig_atomic_t asked_to_stop = 0;

/// On stderr, if somebody takes it: a reader that has stopped reading must not stop this program.
[[gnu::format(printf, 1, 2)]] void say(const char* format, ...) {
  std::array<char, 1000> text;
  va_list values;
  va_start(values, format);
  const int size = std::vsnprintf(text.data(), text.size(), format, values);
  va_end(values);
  pollfd out{STDERR_FILENO, POLLOUT, 0};
  if (size <= 0 || ::poll(&out, 1, 0) != 1 || !(out.revents & POLLOUT)) return;
  [[maybe_unused]] const ssize_t wrote = write(STDERR_FILENO, text.data(), std::min(static_cast<std::size_t>(size), text.size() - 1));
}

// The tracker, as a process ------------------------------------------------------------------------------------------------

class Tracked final : public Restarter::Program {
 public:
  static constexpr int kTheirs = 3;  // the descriptor that the tracker finds `Kept` at

  Tracked(std::string program, std::vector<std::string> arguments, Kept& kept)
      : program_(std::move(program)), arguments_(std::move(arguments)), kept_(kept), fd_(fcntl(kept.fd(), F_DUPFD_CLOEXEC, 10)) {
    arguments_.insert(arguments_.begin(), program_);
    arguments_.insert(arguments_.end(), {"--kept-by", std::to_string(kTheirs)});
  }

  std::string start(std::uint32_t restarts, const std::string& why, const std::string& who) override {
    kept_.starting({restarts, why, who, getpid()});
    std::vector<char*> arguments;
    for (std::string& one : arguments_) arguments.push_back(one.data());
    arguments.push_back(nullptr);
    posix_spawn_file_actions_t files;
    posix_spawnattr_t how;
    posix_spawn_file_actions_init(&files);
    posix_spawnattr_init(&how);
    // It gets what it says things on, what is kept, and no other descriptor: not the console's port, above all.
    posix_spawn_file_actions_adddup2(&files, fd_.get(), kTheirs);
    short flags = POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;  // NOLINT: the system's own type
#ifdef __APPLE__
    for (const int fd : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) posix_spawn_file_actions_addinherit_np(&files, fd);
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#else
    posix_spawn_file_actions_addclosefrom_np(&files, kTheirs + 1);
#endif
    posix_spawnattr_setflags(&how, flags);
    posix_spawnattr_setpgroup(&how, 0);  // a group of its own: what is sent to the tracker's does not come here
    sigset_t none, usual;
    sigemptyset(&none);
    sigemptyset(&usual);
    for (const int one : {SIGINT, SIGTERM, SIGPIPE}) sigaddset(&usual, one);
    posix_spawnattr_setsigmask(&how, &none);
    posix_spawnattr_setsigdefault(&how, &usual);
    const int error = posix_spawnp(&pid_, program_.c_str(), &files, &how, arguments.data(), environ);
    posix_spawnattr_destroy(&how);
    posix_spawn_file_actions_destroy(&files);
    if (error != 0) {
      pid_ = 0;
      return program_ + " could not be started: " + std::strerror(error);
    }
    say("xeyes-run: started xeyes-track, process %d\n", static_cast<int>(pid_));
    return {};
  }

  std::optional<std::string> gone() override {
    if (pid_ == 0) return how_;
    int status = 0;
    const pid_t got = waitpid(pid_, &status, WNOHANG);
    if (got == 0 || (got < 0 && errno == EINTR)) return std::nullopt;
    pid_ = 0;
    if (got < 0) return how_ = "it is gone, and the system does not say how";
    const std::string words = kept_.last_words();
    if (WIFSIGNALED(status)) {
      const int signal = WTERMSIG(status);
      how_ = (signal == SIGKILL || signal == SIGTERM || signal == SIGINT ? "it was killed (signal " : "it crashed (signal ") + std::to_string(signal) + ")";
    } else {
      code_ = WEXITSTATUS(status);
      how_ = code_ == 0 ? "it ended by itself" : "it ended by itself, with code " + std::to_string(code_);
    }
    return how_ += words.empty() ? "" : ": " + words;
  }

  void end(bool at_once) override {
    if (pid_ != 0) kill(pid_, at_once ? SIGKILL : SIGTERM);
  }

  /// `xeyes-track --session-over FOLDER --who WHO`, a process of its own: **this program opens no file**, and one that waits for a
  /// drive that stands still is not this one. 0, and why, if it could not be started.
  pid_t write_over(const std::string& folder, const std::string& who, std::string& why) const {
    std::vector<std::string> words{program_, "--session-over", folder, "--who", who};
    std::vector<char*> arguments;
    for (std::string& one : words) arguments.push_back(one.data());
    arguments.push_back(nullptr);
    posix_spawn_file_actions_t files;
    posix_spawnattr_t how;
    posix_spawn_file_actions_init(&files);
    posix_spawnattr_init(&how);
    short flags = POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;  // NOLINT: the system's own type
#ifdef __APPLE__
    for (const int fd : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) posix_spawn_file_actions_addinherit_np(&files, fd);
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#else
    posix_spawn_file_actions_addclosefrom_np(&files, STDERR_FILENO + 1);
#endif
    posix_spawnattr_setflags(&how, flags);
    posix_spawnattr_setpgroup(&how, 0);
    sigset_t none, usual;
    sigemptyset(&none);
    sigemptyset(&usual);
    for (const int one : {SIGINT, SIGTERM, SIGPIPE}) sigaddset(&usual, one);
    posix_spawnattr_setsigmask(&how, &none);
    posix_spawnattr_setsigdefault(&how, &usual);
    pid_t pid = 0;
    const int error = posix_spawnp(&pid, program_.c_str(), &files, &how, arguments.data(), environ);
    posix_spawnattr_destroy(&how);
    posix_spawn_file_actions_destroy(&files);
    if (error == 0) return pid;
    why = program_ + " could not be started: " + std::strerror(error);
    return 0;
  }
  std::int64_t alive_ns() const override { return kept_.signs().alive_ns; }
  std::int64_t sent_ns() const override { return kept_.signs().sent_ns; }

  /// Its process; 0: none is there.
  pid_t process() const noexcept { return pid_; }
  /// What the last one that ended by itself ended with.
  int code() const noexcept { return code_; }

 private:
  const std::string program_;
  std::vector<std::string> arguments_;
  Kept& kept_;
  const xeyes::Descriptor fd_;
  pid_t pid_ = 0;
  std::string how_;
  int code_ = 1;
};

// Between the console and the tracker ----------------------------------------------------------------------------------------

/// Hands on what the tracker is asked, and answers in its place while there is none. **Every request has one answer, whatever
/// happens to the tracker meanwhile.**
class Between {
 public:
  Between(const std::string& address, Restarter& restarter, const Tracked& tracked, Kept& kept, double answer_within_s)
      : restarter_(restarter), tracked_(tracked), kept_(kept), longest_ns_(std::llround(answer_within_s * 1e9)), console_(context_, address) {}

  const std::string& address() const noexcept { return console_.address(); }

  /// What came, and what the tracker said: handed on. Waits for either, at most so long.
  void turn(std::chrono::milliseconds longest) {
    std::array<zmq::pollitem_t, 2> in{{{console_.socket(), 0, ZMQ_POLLIN, 0}, {nullptr, 0, ZMQ_POLLIN, 0}}};
    if (tracker_) in[1].socket = *tracker_;
    zmq::poll(in.data(), tracker_ ? 2 : 1, longest);
    const std::int64_t now = xeyes::real_clock().now();
    remember();
    if (tracker_ && !(there() && of_ == restarter_.restarts())) lost();
    if (!tracker_ && there()) connect();
    if (tracker_) from_tracker();
    written(now);
    for (Asked& one : asked_) {
      if (one.answered || now - one.at_ns < longest_ns_) continue;
      one.answered = true;
      const std::string why = "the tracker has not answered for " + std::to_string(longest_ns_ / 1'000'000'000) + " s";
      answer(one, one.name == "state" ? state(why) : no(one, why + ". It may still do what was asked: see state"));
    }
    xeyes::ConsoleSocket::Request request;
    for (int k = 0; k < 100 && console_.take(request); ++k) from_console(request, now);
  }

 private:
  static constexpr std::int64_t kFreshNs = 250'000'000;  // a sample no older than that: they come

  struct Asked {
    xeyes::ConsoleSocket::Who who;
    Json id;
    std::string name;
    std::int64_t at_ns = 0;
    bool answered = false;
  };

  /// One that can be asked.
  bool there() const { return restarter_.is() == Restarter::Is::running && kept_.signs().port != 0; }

  void connect() {
    tracker_.emplace(context_, zmq::socket_type::dealer);
    tracker_->set(zmq::sockopt::linger, 0);
    tracker_->set(zmq::sockopt::sndtimeo, 0);
    tracker_->connect("tcp://127.0.0.1:" + std::to_string(kept_.signs().port));
    of_ = restarter_.restarts();
  }

  /// It is gone, or must go: what it was asked is answered here.
  void lost() {
    tracker_.reset();
    for (Asked& one : std::exchange(asked_, {})) {
      if (one.answered) continue;
      answer(one, one.name == "state" ? state() : no(one, "the tracker stopped before it answered (" + restarter_.reason() + "). What was asked may have been done: see state"));
    }
  }

  /// In the order it was asked.
  void from_tracker() {
    zmq::message_t said;
    while (!asked_.empty() && tracker_->recv(said, zmq::recv_flags::dontwait)) {
      if (!asked_.front().answered) console_.answer(asked_.front().who, {said.data<std::uint8_t>(), said.size()});
      asked_.pop_front();
    }
  }

  void from_console(xeyes::ConsoleSocket::Request& request, std::int64_t now) {
    Json out = xeyes::answer_to_nobody();
    try {
      const Json is = xeyes::request_in(request.bytes, out);
      Asked one{std::move(request.who), out["id"], is["do"], now};
      request.who.clear();
      try {
        if (one.name == "restart") restart(is, now);
        else if (one.name == "state" && !tracker_) out = state();
        else if (one.name == "close" && tracked_.process() == 0) {
          if (const std::optional<std::pair<std::string, std::string>> over = close(is)) return write_over(std::move(one), over->first, over->second, now);
          out["recording"] = nullptr, out["until"] = nullptr;
        }
        else if (!tracker_) throw xeyes::No("there is no tracker to ask: " + now_with_it());
        else if (!tracker_->send(zmq::buffer(request.bytes), zmq::send_flags::dontwait)) throw xeyes::No("the tracker has too much to answer: ask again");
        else {
          asked_.push_back(std::move(one));
          return;
        }
        out["ok"] = true, out["id"] = one.id;
      } catch (const xeyes::No& refused) {
        out["why"] = refused.what();
      }
      answer(one, out);
    } catch (const xeyes::No& refused) {
      out["why"] = refused.what();
      console_.answer(request.who, xeyes::packed(out));
    }
  }

  void restart(const Json& request, std::int64_t now) {
    xeyes::Asked values(request);
    const std::string who = values.who();
    values.nothing_else();
    if (const std::string why = restarter_.again(who, now); !why.empty()) throw xeyes::No(why);
  }

  /// The session that would go on with the next tracker does not. With `over`, true: the session's folder and who said it, for wl-xcon's
  /// word that the session is over (`write_over`). Asked again after that word could not be written, it is tried again.
  std::optional<std::pair<std::string, std::string>> close(const Json& request) {
    xeyes::Asked values(request);
    const std::string who = values.who();
    const Json* const over = values.maybe("over");
    if (over && !over->is_boolean()) throw xeyes::No("over is not true or false");
    const bool session_over = over && over->get<bool>();
    values.nothing_else();
    if (writing_) throw xeyes::No("wl-xcon's word that a session is over is being written: ask again");
    const Json kept = session();
    if (kept.is_null() && session_over && unsaid_) return std::pair{*unsaid_, who};
    if (kept.is_null()) throw xeyes::No("no session is open");
    Json all = Json::parse(*kept_.text());
    all["session"] = nullptr;
    kept_.keep(all.dump());
    unsaid_.reset();
    if (!session_over) return std::nullopt;
    return std::pair{kept.value("folder", std::string()), who};
  }

  /// No recording takes wl-xcon's word that the session is over while no tracker runs: the session's folder does, written by a process
  /// of its own. Answered once that has ended, or once it has taken as long as the tracker may.
  void write_over(Asked one, const std::string& folder, const std::string& who, std::int64_t now) {
    unsaid_ = folder;
    std::string why;
    const pid_t pid = tracked_.write_over(folder, who, why);
    if (pid == 0) return answer(one, no(one, "the session is closed, and wl-xcon's word that it is over was not written: " + why + ". Say it again"));
    one.at_ns = now;
    writing_.emplace(Writing{std::move(one), pid});
  }

  void written(std::int64_t now) {
    std::erase_if(late_, [](pid_t pid) { return waitpid(pid, nullptr, WNOHANG) != 0; });
    if (!writing_) return;
    int status = 0;
    pid_t got = waitpid(writing_->pid, &status, WNOHANG);
    if (got < 0 && errno == EINTR) got = 0;
    Asked& one = writing_->one;
    if (got == 0 && now - one.at_ns < longest_ns_) return;
    const std::string again = ". The session is closed: say it again with close and over";
    if (got == 0) {
      late_.push_back(writing_->pid);
      answer(one, no(one, "wl-xcon's word that the session is over was not written in " + std::to_string(longest_ns_ / 1'000'000'000) +
                              " s: the session's drive may stand still" + again));
    } else if (got > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0) {
      unsaid_.reset();
      Json out = xeyes::answer_to_nobody();
      out["ok"] = true, out["recording"] = nullptr, out["until"] = nullptr;
      answer(one, out);
    } else {
      answer(one, no(one, "wl-xcon's word that the session is over could not be written (xeyes-track says why on xeyes-run's output)" + again));
    }
    writing_.reset();
  }

  /// The one that goes on with the next tracker; null: none.
  Json session() const {
    const auto text = kept_.text();
    const Json all = text ? Json::parse(*text, nullptr, false) : Json();
    return all.is_object() ? all.value("session", Json()) : Json();
  }

  std::string now_with_it() const {
    return (restarter_.is() == Restarter::Is::stopped ? "it is stopped. " : "it is being started. ") + restarter_.reason();
  }

  /// `state`, from here. `silent`: what there is to say of a tracker that is there, and does not answer.
  Json state(const std::string& silent = {}) const {
    const bool down = restarter_.is() == Restarter::Is::stopped;
    const std::int64_t age_ns = xeyes::real_clock().now() - sent_ns_;
    Json out{{"v", 1}, {"id", 0}, {"ok", true}, {"why", ""},
             {"running", !silent.empty() ? "running" : down ? "stopped" : "restarting"},
             {"reason", restarter_.reason()},
             {"restarts", restarter_.restarts()},
             {"run", nullptr},
             {"newest_pulse", pulse_},
             {"newest_age_ms", sent_ns_ == 0 ? Json(nullptr) : Json(std::round(static_cast<double>(age_ns) / 1e3) / 1e3)},
             {"recording", nullptr}};
    Json warnings = Json::array();
    if (!silent.empty()) {
      warnings.push_back(silent + (sent_ns_ != 0 && age_ns < kFreshNs ? ". Its samples come all the same" : ", and no sample has come for a while"));
    } else {
      warnings.push_back(down ? "the tracker is stopped, and gives no positions: " + restarter_.reason()
                              : "the tracker is being started, and gives no positions yet" + (restarter_.reason().empty() ? "" : ": " + restarter_.reason()));
      if (const Json open = session(); open.is_object()) {
        warnings.push_back("nothing is recorded now. Session " + open.value("session", std::string()) + " goes on in files of its own once the tracker is there");
      }
    }
    out["warnings"] = warnings;
    return out;
  }

  static Json no(const Asked& one, const std::string& why) { return {{"v", 1}, {"id", one.id}, {"ok", false}, {"why", why}}; }
  void answer(Asked& one, Json with) {
    with["id"] = one.id;
    console_.answer(one.who, xeyes::packed(with));
  }

  /// The last sample there was, also once its tracker is gone.
  void remember() {
    const Kept::Signs& signs = kept_.signs();
    if (const std::int64_t sent = signs.sent_ns; sent != 0) sent_ns_ = sent, pulse_ = signs.pulse;
  }

  Restarter& restarter_;
  const Tracked& tracked_;
  Kept& kept_;
  const std::int64_t longest_ns_;
  zmq::context_t context_{1};
  xeyes::ConsoleSocket console_;
  std::optional<zmq::socket_t> tracker_;
  std::uint32_t of_ = 0;  // which start of it
  std::deque<Asked> asked_;
  struct Writing {
    Asked one;
    pid_t pid;
  };
  std::optional<Writing> writing_;      // wl-xcon's word that a session is over, on its way to the session's folder
  std::vector<pid_t> late_;              // what wrote it too slowly: ended when it ends
  std::optional<std::string> unsaid_;    // the folder of a session whose end was asked for and not written
  std::int64_t sent_ns_ = 0;
  std::uint64_t pulse_ = 0;
};

// The program ---------------------------------------------------------------------------------------------------------------

double number(const std::map<std::string, std::string>& given, const std::string& name, double usual, double most) {
  if (!given.contains(name)) return usual;
  char* end = nullptr;
  const double is = std::strtod(given.at(name).c_str(), &end);
  if (given.at(name).empty() || *end != '\0' || !(is >= 0 && is <= most)) throw std::invalid_argument(name + " is a number from 0 to " + std::to_string(std::lround(most)));
  return is;
}

int run(std::span<char*> args) {
  const auto wrong = [] {
    std::fputs(kUsage, stderr);
    return 2;
  };
  std::map<std::string, std::string> given;
  std::size_t at = 1;
  for (; at < args.size() && std::string_view(args[at]) != "--"; at += 2) {
    constexpr std::array<std::string_view, 9> kNames{"--still", "--start-within", "--end-within", "--close-within", "--restarts",
                                                     "--within", "--again-after", "--answer-within", "--program"};
    if (std::find(kNames.begin(), kNames.end(), args[at]) == kNames.end() || at + 1 == args.size()) return wrong();
    given[args[at]] = args[at + 1];
  }
  if (at >= args.size()) return wrong();
  std::vector<std::string> theirs(args.begin() + static_cast<std::ptrdiff_t>(at) + 1, args.end());
  const auto control = std::find(theirs.begin(), theirs.end(), "--control");
  if (control == theirs.end() || control + 1 == theirs.end()) return wrong();
  const std::string address = "tcp://" + std::exchange(*(control + 1), "127.0.0.1:0");

  Restarter::Limits limits;
  constexpr double kDay = 86'400;
  limits.still_s = number(given, "--still", limits.still_s, kDay);
  limits.start_within_s = number(given, "--start-within", limits.start_within_s, kDay);
  limits.end_within_s = number(given, "--end-within", limits.end_within_s, kDay);
  limits.close_within_s = number(given, "--close-within", limits.close_within_s, kDay);
  limits.restarts = static_cast<int>(number(given, "--restarts", limits.restarts, 100));
  limits.within_s = 60 * number(given, "--within", limits.within_s / 60, kDay);
  limits.again_after_s = number(given, "--again-after", limits.again_after_s, kDay);
  std::string program = given.contains("--program") ? given["--program"] : "";
  if (program.empty()) {
    const std::string own = args[0];
    const std::size_t slash = own.rfind('/');
    program = (slash == std::string::npos ? "" : own.substr(0, slash + 1)) + "xeyes-track";
  }

  std::signal(SIGINT, [](int) { asked_to_stop = asked_to_stop + 1; });
  std::signal(SIGTERM, [](int) { asked_to_stop = asked_to_stop + 1; });
  std::signal(SIGPIPE, SIG_IGN);
  Kept kept = Kept::made();
  Tracked tracked(program, theirs, kept);
  Restarter restarter(tracked, limits);
  Between between(address, restarter, tracked, kept, number(given, "--answer-within", xeyes::kAnswerWithinS, kDay));

  const auto trouble = [](const char* what) {
    say("xeyes-run: %s\n", what);
    ::poll(nullptr, 0, 10);
  };
  bool told = false;
  std::string reason;
  Restarter::Is was = Restarter::Is::restarting;
  while (restarter.is() != Restarter::Is::over) {
    const std::int64_t now = xeyes::real_clock().now();
    if (asked_to_stop > 0) restarter.stop(now);
    if (asked_to_stop > 1) tracked.end(true);
    restarter.look(now);
    if (restarter.never_began()) {
      say("xeyes-run: it never began. %s\n", restarter.reason().c_str());
      return tracked.code() == 0 ? 1 : tracked.code();
    }
    if (!told && kept.signs().port != 0) {
      told = true;
      say("xeyes-run: answers at %s\n", between.address().c_str());
    }
    if (restarter.is() != was || restarter.reason() != reason) {
      was = restarter.is(), reason = restarter.reason();
      if (!reason.empty()) say("xeyes-run: %s%s\n", was == Restarter::Is::stopped ? "STOPPED. " : was == Restarter::Is::running ? "started again. " : "", reason.c_str());
    }
    if (asked_to_stop > 0 && was == Restarter::Is::stopped) {
      say("xeyes-run: process %d is still there, and has the cameras\n", static_cast<int>(tracked.process()));
      return 1;
    }
    try {
      between.turn(10ms);
    } catch (const zmq::error_t& e) {  // a signal, for one
      if (e.num() != EINTR) trouble(e.what());
    } catch (const std::exception& e) {  // one question that could not be answered is no reason to leave the tracker alone
      trouble(e.what());
    }
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(std::span(argv, static_cast<std::size_t>(argc)));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "xeyes-run: %s\n", e.what());
    return 1;
  }
}
