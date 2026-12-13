#pragma once

#include <internal/BlobCache.hpp>

namespace blobs::internal {

class MemoryState {
  friend class blobs::Session;
public:
  using LruEntry = blobs::internal::BlobCache::CachedBlob::LruEntry;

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


  /** An RAII structure returned by ProtectCurrentHead() that will call Unprotect() in its destructor
   */
  class ProtectionMarker {
    friend class MemoryState;
  public:
    ProtectionMarker();
    ~ProtectionMarker();
    ProtectionMarker(ProtectionMarker&& other);
    ProtectionMarker& operator=(ProtectionMarker&& other);

    /** Returns true if the marker will call unprotect and false if this is a default contructed marker
     */
    explicit operator bool() const;

  private:
    ProtectionMarker(MemoryState& memory);
    MemoryState* memory;
  };



  /** Mark the current LRU head as protected from LRU eviction. LRU eviction will only evict entries up the current head.
   *  These calls MUST NOT be nested, because a previous protection marker is simply overwritten.
   */
  ProtectionMarker ProtectCurrentHead();


private:
  /** Unmarks the currently protected element as protected.
   */
  void Unprotect();

  /** Called in register to evict the least recently used entries to make enough space for
   *  a new entry of the given size.
   */
  void MakeSpace(size_t size);

  /** Returns true if the LRU list's tail should be evicted when registering a new entry of the given size.
   */
  bool ShouldEvictTail(size_t size) const;

  struct Lru {
    LruEntry* head = nullptr;
    LruEntry* tail = nullptr;

    /** ProtectHead() will write the current head in here to prevent it from getting evicted by LRU eviction
     */
    LruEntry* protect = nullptr;
  } lru;

  size_t evictableMemory = 0;
  
  /** The session's memory limit. This limit can be dynamically changed by calling Session::SetMemoryLimit().
   */
  size_t memoryLimit = std::numeric_limits<size_t>::max();
};

}
