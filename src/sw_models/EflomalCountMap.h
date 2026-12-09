#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// Map from a word index to a float count for the Eflomal sampler's lexical counts.
//
// The sampler does about twenty lookups, most of them misses, for each update. So
// this is a linear-probing table of 8-byte slots with a one-multiply hash and a
// load factor of at most 1/2, where a miss usually ends on the first slot. Erasing
// shifts the following run back, which leaves no tombstones.
class EflomalCountMap
{
public:
  struct Slot
  {
    std::uint32_t key;
    float value;
  };

  // Never a valid word index: vocabularies are far smaller than 2^32 - 1.
  static constexpr std::uint32_t EmptyKey = 0xFFFFFFFFu;

  EflomalCountMap() = default;

  EflomalCountMap(const EflomalCountMap& other)
  {
    copyFrom(other);
  }

  EflomalCountMap(EflomalCountMap&& other) noexcept
      : slots{other.slots}, mask{other.mask}, shift{other.shift}, count{other.count}
  {
    other.release();
  }

  EflomalCountMap& operator=(const EflomalCountMap& other)
  {
    if (this != &other)
    {
      delete[] slots;
      release();
      copyFrom(other);
    }
    return *this;
  }

  EflomalCountMap& operator=(EflomalCountMap&& other) noexcept
  {
    if (this != &other)
    {
      delete[] slots;
      slots = other.slots;
      mask = other.mask;
      shift = other.shift;
      count = other.count;
      other.release();
    }
    return *this;
  }

  ~EflomalCountMap()
  {
    delete[] slots;
  }

  bool empty() const
  {
    return count == 0;
  }

  std::size_t size() const
  {
    return count;
  }

  // The slot holding key, or nullptr. The pointer stays valid until the next
  // insertion or erasure.
  Slot* find(std::uint32_t key)
  {
    if (slots == nullptr)
      return nullptr;
    std::uint32_t idx = home(key);
    for (;;)
    {
      Slot& slot = slots[idx];
      if (slot.key == key)
        return &slot;
      if (slot.key == EmptyKey)
        return nullptr;
      idx = (idx + 1) & mask;
    }
  }

  const Slot* find(std::uint32_t key) const
  {
    return const_cast<EflomalCountMap*>(this)->find(key);
  }

  // The count stored for key, or 0 when it has none. Requires hasSlots(), so that
  // a caller looking up many keys tests for that once.
  float countOf(std::uint32_t key) const
  {
    std::uint32_t idx = home(key);
    for (;;)
    {
      const Slot& slot = slots[idx];
      if (slot.key == key)
        return slot.value;
      if (slot.key == EmptyKey)
        return 0.0f;
      idx = (idx + 1) & mask;
    }
  }

  // False for a map that has never held an entry; countOf must not be called then.
  bool hasSlots() const
  {
    return slots != nullptr;
  }

  // The count for key, inserted as 0 if it was absent.
  float& operator[](std::uint32_t key)
  {
    if (Slot* slot = find(key))
      return slot->value;
    if ((count + 1) * 2 > capacity())
      rehash(capacity() == 0 ? MinCapacity : capacity() * 2);
    Slot& slot = *emptySlotFor(key);
    slot.key = key;
    slot.value = 0.0f;
    ++count;
    return slot.value;
  }

  // Removes the entry in slot, which must have come from find on this map.
  void erase(Slot* slot)
  {
    std::uint32_t hole = (std::uint32_t)(slot - slots);
    std::uint32_t next = hole;
    for (;;)
    {
      next = (next + 1) & mask;
      if (slots[next].key == EmptyKey)
        break;
      // An entry may move back into the hole only if its home slot is not
      // cyclically inside (hole, next]; otherwise a lookup would miss it.
      std::uint32_t h = home(slots[next].key);
      bool homeInside = hole <= next ? (hole < h && h <= next) : (hole < h || h <= next);
      if (homeInside)
        continue;
      slots[hole] = slots[next];
      hole = next;
    }
    slots[hole].key = EmptyKey;
    --count;
  }

  // Calls visit(key, count) for every entry, in unspecified order.
  template <class Visitor>
  void forEach(Visitor visit) const
  {
    for (std::uint32_t i = 0; i < capacity(); ++i)
      if (slots[i].key != EmptyKey)
        visit(slots[i].key, slots[i].value);
  }

private:
  static constexpr std::uint32_t MinCapacity = 8;

  std::uint32_t capacity() const
  {
    return slots == nullptr ? 0 : mask + 1;
  }

  // Fibonacci hashing. Word indices are small consecutive integers, and the high
  // bits of the product, which give the slot, are well mixed even for those.
  std::uint32_t home(std::uint32_t key) const
  {
    return (key * 0x9E3779B1u) >> shift;
  }

  Slot* emptySlotFor(std::uint32_t key)
  {
    std::uint32_t idx = home(key);
    while (slots[idx].key != EmptyKey)
      idx = (idx + 1) & mask;
    return &slots[idx];
  }

  // newCapacity must be a power of two, at least MinCapacity, that holds the
  // current entries at a load factor of at most 1/2.
  void rehash(std::uint32_t newCapacity)
  {
    Slot* oldSlots = slots;
    std::uint32_t oldCapacity = capacity();
    slots = new Slot[newCapacity];
    std::memset(slots, 0xFF, sizeof(Slot) * newCapacity); // every key = EmptyKey
    mask = newCapacity - 1;
    shift = 32;
    for (std::uint32_t c = newCapacity; c > 1; c >>= 1)
      --shift;
    for (std::uint32_t i = 0; i < oldCapacity; ++i)
      if (oldSlots[i].key != EmptyKey)
        *emptySlotFor(oldSlots[i].key) = oldSlots[i];
    delete[] oldSlots;
  }

  void copyFrom(const EflomalCountMap& other)
  {
    mask = other.mask;
    shift = other.shift;
    count = other.count;
    if (other.slots != nullptr)
    {
      slots = new Slot[other.capacity()];
      std::memcpy(slots, other.slots, sizeof(Slot) * other.capacity());
    }
  }

  void release()
  {
    slots = nullptr;
    mask = 0;
    shift = 0;
    count = 0;
  }

  Slot* slots = nullptr;
  std::uint32_t mask = 0;
  std::uint32_t shift = 0;
  std::uint32_t count = 0;
};
