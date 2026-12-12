#pragma once

#include <internal/BlobCache.hpp>

namespace blobs::internal {

class MemoryState {
public:
  using LruEntry = BlobCache::CachedBlob::LruEntry;

  static_assert(!"Memory limit");

  /** Registers a new entry to the LRU list and puts enters it as new head
   * 
   * @param entry the entry to register
   * @param size the entry's current size
   */
  void Register(LruEntry& entry, size_t size);

  /** Just deregisters the LRU entry from the LRU list. DOES NOT evict the entry.
   *  
   * @param entry the entry to remove
   * @param size the size of the entry (evictableMemory) will be reduced accordingly
   */
  void Deregister(LruEntry& entry, size_t size);

  /** Moves a previously registerd LRU entry to the head of the LRU list
   *
   * @param entry the entry to move to the head of the LRU list
   * @param sizeChange optional change in size to apply to evictableMemory in case the entry
   *                   has changed in size during the last access.
   */
  void Touch(LruEntry& entry, int64_t sizeChange = 0);

private:
  /** Called in register to evict the least recently used entries to make enough space for
   *  a new entry of the given size.
   */
  void MakeSpace(size_t size);

  struct Lru {
    LruEntry* head = nullptr;
    LruEntry* tail = nullptr;
  } lru;

  size_t evictableMemory = 0;
  size_t memoryLimit = std::numeric_limits<size_t>::max();
};

}
