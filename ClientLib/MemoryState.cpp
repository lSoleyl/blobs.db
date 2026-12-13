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

MemoryState::ProtectionMarker::ProtectionMarker() : memory(nullptr) {}
MemoryState::ProtectionMarker::ProtectionMarker(MemoryState& memory) : memory(&memory) {}

MemoryState::ProtectionMarker::~ProtectionMarker() {
  if (memory) {
    memory->Unprotect();
  }
}

MemoryState::ProtectionMarker::ProtectionMarker(ProtectionMarker&& other) : memory(other.memory) {
  other.memory = nullptr;
}

MemoryState::ProtectionMarker& MemoryState::ProtectionMarker::operator=(ProtectionMarker&& other) {
  std::swap(memory, other.memory);
  return *this;
}

MemoryState::ProtectionMarker::operator bool() const {
  return memory != nullptr;
}


MemoryState::ProtectionMarker MemoryState::ProtectCurrentHead() {
  assert(!lru.protect);
  lru.protect = lru.head;
  return ProtectionMarker(*this);
}

void MemoryState::Unprotect() {
  lru.protect = nullptr;
}




void MemoryState::MakeSpace(size_t size) {
  while (ShouldEvictTail(size)) {
    // Entering the new element would exceed the memory limit and we have memory to evict
    assert(lru.tail); // having evictable memory implies that we have at least one element in the LRU list
    
    // Evict the tail (this will deregister this entry from the LRU and delete the cached blob itself)
    lru.tail->Evict(*this);
  }
}


bool MemoryState::ShouldEvictTail(size_t size) const {
  if (evictableMemory + size <= memoryLimit) {
    // The memory limit is not reached by adding the new element
    return false;
  }

  if (!evictableMemory) {
    // The LRU list is already empty, there is nothing to evict
    // This state can be reached if the memory limit is set to 0
    return false;
  }

  if (lru.tail == lru.protect) {
    // The current LRU tail is now the head element that was marked with ProtectCurrentHead()
    // We must stop evicting here, otherwise multi blob requests will not work
    // This should only happen with very small memory limit values
    return false;
  }

  return true;
}


}