#pragma once

// meshdevelop fork: `ota check` (and the check `ota update` does first) over HTTPS.
//
// DMC's server answers over plain HTTP, so their check skips TLS to save memory.
// The fork's manifest is on GitHub Pages, which redirects HTTP to HTTPS, and the
// check does not follow redirects. build.sh sets OTA_CHECK_HTTPS together with
// the fork's update address (FORK_OTA_URL); without it nothing changes.

#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace OtaCheckTls {

#if defined(OTA_CHECK_HTTPS)
constexpr bool kEnabled = true;
#else
constexpr bool kEnabled = false;
#endif

// Certificate checks need more stack than a plain request. 16 KB is what the
// geofence list download uses for the same kind of request to the same host.
constexpr size_t kPlainStack = 8192;
constexpr size_t kTlsStack = 16384;
constexpr size_t stackBytes(bool tls) { return tls ? kTlsStack : kPlainStack; }

// The MQTT connections stay up during a check, so leave them enough internal
// memory. Same limits as the geofence download, less the stack that is already
// taken when this is asked.
constexpr size_t kMinFree = 72u * 1024u - kTlsStack;
constexpr size_t kMinLargest = 24u * 1024u;
constexpr bool memoryOk(size_t free_bytes, size_t largest_block) {
  return free_bytes >= kMinFree && largest_block >= kMinLargest;
}

// "<base>/<variant>.json"; without `tls` an https base is read over plain HTTP.
// False when it does not fit.
inline bool manifestUrl(const char* base, const char* variant, bool tls, char* out, size_t out_size) {
  const bool to_plain = !tls && strncmp(base, "https://", 8) == 0;
  const int n = snprintf(out, out_size, "%s%s/%s.json", to_plain ? "http://" : "", to_plain ? base + 8 : base, variant);
  return n > 0 && (size_t)n < out_size;
}

}  // namespace OtaCheckTls
