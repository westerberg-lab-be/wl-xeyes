#include "xcore/lab_clock.hpp"

#include <chrono>

#ifdef __linux__
#include <sys/timex.h>
#endif

namespace xcore {

LabClock lab_time(const Clock& clock) {
  const auto ahead = [&clock] {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count() - clock.now();
  };
  if (&clock == &real_clock()) return [ahead](std::int64_t ns) { return LabTime{ns + ahead()}; };
  return [fixed = ahead()](std::int64_t ns) { return LabTime{ns + fixed}; };
}

LabClockState lab_clock_state() noexcept {
  LabClockState out;
#ifdef __linux__
  timex asked{};  // `modes` 0: nothing is changed, and no right to change it is needed
  const int said = adjtimex(&asked);
  if (said < 0) return out;
  const bool set = said != TIME_ERROR && (asked.status & STA_UNSYNC) == 0;
  out.is = set ? LabClockState::Is::synchronized : LabClockState::Is::not_synchronized;
  out.offset_ns = std::int64_t{asked.offset} * ((asked.status & STA_NANO) != 0 ? 1 : 1000);
  out.error_ns = std::int64_t{asked.esterror} * 1000, out.most_ns = std::int64_t{asked.maxerror} * 1000;
#endif
  return out;
}

}  // namespace xcore
