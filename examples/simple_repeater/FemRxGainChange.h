#pragma once

// meshdevelop fork: reset the noise floor estimate after the LNA is switched.
//
// The estimate (RadioLibWrapper) only accepts RSSI samples below "current
// floor + 14 dB", so it follows a drop at once but cannot follow a rise: after
// `set radio.fem.rxgain on` the real floor jumps ~20 dB, every sample is
// rejected, and the value drifts down instead. resetAGC() restarts the
// estimate from scratch (as a reboot does), so the repeater calls it once the
// radio is idle after a successful change. Firmware-free so the native tests
// run it.

#include <string.h>

namespace FemRxGainChange {

static const char COMMAND[] = "set radio.fem.rxgain ";

// True for a `set radio.fem.rxgain <state>` that the board applied ("OK ...").
inline bool isChange(const char* command, const char* reply) {
  if (command == nullptr || reply == nullptr) return false;
  size_t n = sizeof(COMMAND) - 1;
  if (strncmp(command, COMMAND, n) != 0 || command[n] == '\0') return false;
  return strncmp(reply, "OK", 2) == 0;
}

// A reset waiting for the radio to be idle. poll() calls `reset` (which runs
// resetAGC() and returns the noise floor afterwards) when the radio is neither
// sending nor receiving, the same moment Dispatcher picks for its own periodic
// resetAGC(); a
// floor of 0 means the reset took effect, anything else means resetAGC()
// skipped it (a packet waiting to be read) and it is tried again next loop.
class PendingReset {
 public:
  void mark() { _pending = true; }
  bool pending() const { return _pending; }

  template <typename ResetFn>
  void poll(bool busy, ResetFn reset) {
    if (!_pending || busy) return;
    if (reset() == 0) _pending = false;
  }

 private:
  bool _pending = false;
};

}  // namespace FemRxGainChange
