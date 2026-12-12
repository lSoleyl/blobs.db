#include "pch.hpp"
#include <internal/MemoryState.hpp>


namespace blobs::internal {


void MemoryState::Register(LruEntry& entry, size_t size) {
  assert(entry.owner && !entry.prev && !entry.next); // owner should be already set when entering into the LRU and the entry itself must not be in LRU yet

  // Evict entries from list to make space for the new entry
  MakeSpace(size);
  
  if (auto oldHead = std::exchange(lru.head, &entry)) {
    // Not the first entry -> link both entries
    entry.next = oldHead;
    oldHead->prev = &entry;
  } else {
    // This is the only entry in the list, so it is also the tail
    lru.tail = &entry;
  }

  evictableMemory += size;
}

void MemoryState::Deregister(LruEntry& entry, size_t size) {
  assert(entry.next || entry.prev || (lru.head == &entry && lru.tail == &entry)); // Ensure the entry has actually been entered into the LRU
  assert(size <= evictableMemory); // otherwise we counted some size change wrongly

  auto next = std::exchange(entry.next, nullptr);
  auto prev = std::exchange(entry.prev, nullptr);

  if (lru.head == &entry) {
    // We removed the head, replace by next (nullptr if entry was the only entry in list)
    lru.head = next;
  }

  if (lru.tail == &entry) {
    // We removed the tail, replace by prev (nullptr if entry was the only entry in list)
    lru.tail = prev;
  }

  if (next) {
    // Link next entry to previous entry (nullptr if this was the head entry in list)
    next->prev = prev; 
  }
  
  if (prev) {
    // Link previous entry to next entry (nullptr if this was the tail enty in list)
    prev->next = next; 
  }

  evictableMemory -= size;
}


void MemoryState::Touch(LruEntry& entry, int64_t sizeChange) {
  assert(entry.next || entry.prev || (lru.head == &entry && lru.tail == &entry)); // Ensure the entry has actually been entered into the LRU
  assert(sizeChange >= 0 || static_cast<size_t>(-sizeChange) <= evictableMemory); // Make sure we cannot underflow the evictable memory


  if (entry.prev) {
    // Entry is not the first entry, so we have to move it
    if (entry.next) {
      // Entry is somewhere in the middle of the list
      // Link next and prev to each other
      entry.prev->next = entry.next;
      entry.next->prev = entry.prev;
    } else {
      // Entry is the last entry of the list
      entry.prev->next = nullptr;
      lru.tail = entry.prev;
    }

    // Now insert at head of list
    auto oldHead = std::exchange(lru.head, &entry);
    entry.prev = nullptr;
    entry.next = oldHead;
    oldHead->prev = &entry;
  } 
  // else this entry is already the LRU head, so nothing to do

  evictableMemory += sizeChange;
}


void MemoryState::MakeSpace(size_t size) {
  static_assert(!"check for the multi blob marker here too (to ensure all returned blobs of a multi blob request stay cached)");

  while (evictableMemory + size > memoryLimit && evictableMemory) {
    // Entering the new element would exceed the memory limit and we have memory to evict
    assert(lru.tail); // having evictable memory implies that we have at least one element in the LRU list
    
    // Evict the tail (this will deregister this entry from the LRU and delete the cached blob itself)
    lru.tail->Evict(*this);
  }
}


}