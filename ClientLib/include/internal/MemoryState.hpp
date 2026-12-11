#pragma once

#include <internal/BlobCache.hpp>

namespace blobs::internal {

class MemoryState {
public:
  using LruEntry = BlobCache::CachedBlob::LruEntry;

  static_assert(!"Memory limit");
  static_assert(!"Keep track of currently used memory");
  

  /** Moves a previously registerd LRU entry to the head of the LRU list
   */
  void Touch(LruEntry& entry);

  /** Registers a new entry to the LRU list
   */
  void Register(LruEntry& entry);

  /** Just deregisters the LRU entry from the LRU list. DOES NOT evict the entry.
   */
  void Deregister(LruEntry& entry);


  struct {
    LruEntry* head = nullptr;
    LruEntry* tail = nullptr;
  } lru;
};

}
