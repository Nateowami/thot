#include "sw_models/EflomalCountMap.h"

#include <gtest/gtest.h>
#include <random>
#include <unordered_map>
#include <utility>

namespace
{
void expectSameContents(const EflomalCountMap& map, const std::unordered_map<std::uint32_t, float>& expected)
{
  ASSERT_EQ(map.size(), expected.size());
  std::unordered_map<std::uint32_t, float> visited;
  map.forEach([&](std::uint32_t key, float value) { EXPECT_TRUE(visited.emplace(key, value).second); });
  EXPECT_EQ(visited, expected);
  for (const auto& entry : expected)
  {
    const EflomalCountMap::Slot* slot = map.find(entry.first);
    ASSERT_NE(slot, nullptr);
    EXPECT_EQ(slot->value, entry.second);
    EXPECT_EQ(map.countOf(entry.first), entry.second);
  }
}
} // namespace

TEST(EflomalCountMapTest, emptyMap)
{
  EflomalCountMap map;
  EXPECT_TRUE(map.empty());
  EXPECT_EQ(map.size(), 0u);
  EXPECT_FALSE(map.hasSlots());
  EXPECT_EQ(map.find(7), nullptr);
  int visits = 0;
  map.forEach([&](std::uint32_t, float) { ++visits; });
  EXPECT_EQ(visits, 0);
}

TEST(EflomalCountMapTest, insertReadsBackAndMissesReadZero)
{
  EflomalCountMap map;
  map[3] += 1;
  map[3] += 1;
  map[0] += 5;

  EXPECT_TRUE(map.hasSlots());
  EXPECT_EQ(map.size(), 2u);
  EXPECT_EQ(map.countOf(3), 2.0f);
  EXPECT_EQ(map.countOf(0), 5.0f);
  EXPECT_EQ(map.countOf(4), 0.0f);
  EXPECT_EQ(map.find(4), nullptr);
}

TEST(EflomalCountMapTest, emptiedMapStillAnswersLookups)
{
  EflomalCountMap map;
  map[11] += 1;
  map.erase(map.find(11));

  EXPECT_TRUE(map.empty());
  EXPECT_TRUE(map.hasSlots());
  EXPECT_EQ(map.countOf(11), 0.0f);
  EXPECT_EQ(map.find(11), nullptr);
}

TEST(EflomalCountMapTest, growthKeepsEveryEntry)
{
  EflomalCountMap map;
  std::unordered_map<std::uint32_t, float> expected;
  for (std::uint32_t key = 0; key < 5000; ++key)
  {
    map[key * 7] = (float)key;
    expected[key * 7] = (float)key;
  }
  expectSameContents(map, expected);
  EXPECT_EQ(map.countOf(3), 0.0f);
}

// Erasing from the middle of a run of colliding entries must leave the rest of
// the run reachable. A random mix of inserts, increments and erasures over a small
// key range keeps the table dense enough to exercise runs that wrap around the end
// of the slot array, and is checked against std::unordered_map throughout.
TEST(EflomalCountMapTest, randomOperationsMatchReferenceMap)
{
  std::mt19937 rng(12345);
  for (std::uint32_t keyRange : {6u, 40u, 700u})
  {
    EflomalCountMap map;
    std::unordered_map<std::uint32_t, float> expected;
    std::uniform_int_distribution<std::uint32_t> pickKey(0, keyRange - 1);
    std::uniform_int_distribution<int> pickOp(0, 2);
    for (int step = 0; step < 20000; ++step)
    {
      // spread the keys so that they are not consecutive integers
      std::uint32_t key = pickKey(rng) * 2654435u;
      if (pickOp(rng) != 0)
      {
        map[key] += 1;
        expected[key] += 1;
      }
      else if (EflomalCountMap::Slot* slot = map.find(key))
      {
        map.erase(slot);
        ASSERT_EQ(expected.erase(key), 1u);
      }
      else
      {
        ASSERT_EQ(expected.count(key), 0u);
      }
      if (step % 500 == 0)
        expectSameContents(map, expected);
    }
    expectSameContents(map, expected);
  }
}

TEST(EflomalCountMapTest, copyIsIndependentAndMoveTransfers)
{
  EflomalCountMap original;
  for (std::uint32_t key = 1; key <= 20; ++key)
    original[key] = (float)key;

  EflomalCountMap copy(original);
  copy[5] = 50;
  copy[99] = 1;
  EXPECT_EQ(original.countOf(5), 5.0f);
  EXPECT_EQ(original.find(99), nullptr);
  EXPECT_EQ(copy.countOf(5), 50.0f);
  EXPECT_EQ(copy.size(), 21u);

  EflomalCountMap assigned;
  assigned[1] = 7;
  assigned = original;
  EXPECT_EQ(assigned.size(), 20u);
  EXPECT_EQ(assigned.countOf(1), 1.0f);

  EflomalCountMap moved(std::move(copy));
  EXPECT_EQ(moved.size(), 21u);
  EXPECT_EQ(moved.countOf(99), 1.0f);
  EXPECT_TRUE(copy.empty());
  EXPECT_FALSE(copy.hasSlots());

  EflomalCountMap moveAssigned;
  moveAssigned = std::move(moved);
  EXPECT_EQ(moveAssigned.countOf(5), 50.0f);
  EXPECT_TRUE(moved.empty());
}
