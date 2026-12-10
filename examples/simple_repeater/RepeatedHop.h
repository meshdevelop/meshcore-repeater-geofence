#pragma once

// Path check for the repeated-hop rule (meshdevelop fork, LoopFilter.h): does the
// same repeater hash occur twice in a path? Firmware-free so the native tests
// run it directly.

#include <stdint.h>
#include <string.h>

namespace RepeatedHop {

// True when two hops of `count` hashes of `hash_size` bytes are the same.
// 1-byte hashes are never judged: one byte matches repeaters everywhere, so a
// repeat there says nothing about a loop.
inline bool found(const uint8_t* path, uint8_t hash_size, uint8_t count) {
  if (path == nullptr || hash_size < 2 || count < 2) return false;
  for (uint8_t i = 1; i < count; i++) {
    const uint8_t* hop = path + (size_t)i * hash_size;
    for (uint8_t j = 0; j < i; j++) {
      if (memcmp(hop, path + (size_t)j * hash_size, hash_size) == 0) return true;
    }
  }
  return false;
}

}  // namespace RepeatedHop
