#pragma once

// The loop check setting of older meshdevelop fork builds (up to rmb-v1.19.0.6
// and 43fad02), which had their own `filter loop` with its own settings file.
// DMC has the same check since 18 Dec 2026, stored in FilterPrefs::loop_check.
// Filter::load() asks here only while /filter_prefs has no such field yet, so a
// repeater that had the check on keeps it on. Nothing is written: the first
// change of any filter setting stores the field, and this file is ignored.
//
// "No such field yet" needs care. /filter_prefs is the raw struct, and before the
// loop field it ended with snr_min plus 3 padding bytes (2024 bytes in all).
// loop_check and whitelist_enabled now sit in those padding bytes, so the file is
// long enough to hold them without holding them. rmb-v1.19.0.7 got this wrong and
// lost the setting. endOfLayout() gives the size of such an old file.

#include <stddef.h>
#include <string.h>

#include <Arduino.h>
#include <helpers/IdentityStore.h>  // File and the platform filesystem, as ClientACL uses

#define LEGACY_LOOP_PREFS_FILE "/loop_prefs"

namespace LegacyLoopPref {

// sizeof a struct whose last field ends at `end`.
constexpr size_t endOfLayout(size_t end, size_t align) {
  return (end + align - 1) / align * align;
}

// "LOOP", version (1 or later), enabled.
inline bool decode(const uint8_t* in, size_t len) {
  return len >= 6 && memcmp(in, "LOOP", 4) == 0 && in[4] >= 1 && in[5] != 0;
}

template <typename FS>
bool enabled(FS* fs) {
  if (fs == nullptr || !fs->exists(LEGACY_LOOP_PREFS_FILE)) return false;
#if defined(RP2040_PLATFORM)
  File file = fs->open(LEGACY_LOOP_PREFS_FILE, "r");
#else
  File file = fs->open(LEGACY_LOOP_PREFS_FILE);
#endif
  if (!file) return false;
  uint8_t buf[6];
  int got = file.read(buf, sizeof(buf));
  file.close();
  return got > 0 && decode(buf, (size_t)got);
}

}  // namespace LegacyLoopPref
