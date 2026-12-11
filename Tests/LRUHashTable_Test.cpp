/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

// Tests of LRUHashTable, the table of the caches' entries (Engine/Cache.h): the record of a key moves to the most recent
// end when it is looked up or gets a value, insert(key, list) leaves an existing record alone, evict() takes the least
// recently used value that nothing else references, and the iterators go from the least to the most recently used key.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/LRUHashTable.h"

namespace {
typedef std::shared_ptr<int> Value;
typedef LRUHashTable<int, Value> Table;

// The keys, from the least to the most recently used
std::vector<int>
keysOf(const Table & table)
{
    std::vector<int> keys;
    for (Table::const_iterator it = table.begin(); it != table.end(); ++it) {
        keys.push_back(it->first);
    }

    return keys;
}

Value
makeValue(int v)
{
    return std::make_shared<int>(v);
}
} // anon namespace

TEST(LRUHashTable, InsertAppendsValuesAndMakesTheKeyMostRecent)
{
    Table table;

    table.insert( 1, makeValue(10) );
    table.insert( 2, makeValue(20) );
    table.insert( 3, makeValue(30) );
    EXPECT_EQ( (std::vector<int> {1, 2, 3}), keysOf(table) );
    EXPECT_EQ( 3u, table.size() );

    table.insert( 1, makeValue(11) );
    EXPECT_EQ( (std::vector<int> {2, 3, 1}), keysOf(table) );
    EXPECT_EQ( 3u, table.size() ) << "size() is the number of keys";
    Table::iterator it = table(1);
    ASSERT_NE( table.end(), it );
    ASSERT_EQ( 2u, it->second.size() );
    EXPECT_EQ( 10, *it->second.front() );
    EXPECT_EQ( 11, *it->second.back() );
}

TEST(LRUHashTable, LookupMakesTheKeyMostRecent)
{
    Table table;

    table.insert( 1, makeValue(10) );
    table.insert( 2, makeValue(20) );
    table.insert( 3, makeValue(30) );

    Table::iterator it = table(1);
    ASSERT_NE( table.end(), it );
    EXPECT_EQ( 1, it->first );
    EXPECT_EQ( 10, *it->second.front() );
    EXPECT_EQ( (std::vector<int> {2, 3, 1}), keysOf(table) );

    table(3);
    EXPECT_EQ( (std::vector<int> {2, 1, 3}), keysOf(table) );

    EXPECT_EQ( table.end(), table(4) );
    EXPECT_EQ( (std::vector<int> {2, 1, 3}), keysOf(table) ) << "a missing key changes nothing";
}

TEST(LRUHashTable, InsertListLeavesAnExistingKeyAlone)
{
    Table table;

    table.insert( 1, Table::value_type(1, makeValue(10) ) );
    table.insert( 2, Table::value_type(1, makeValue(20) ) );
    EXPECT_EQ( (std::vector<int> {1, 2}), keysOf(table) );

    Table::value_type other;
    other.push_back( makeValue(11) );
    other.push_back( makeValue(12) );
    table.insert(1, other);
    EXPECT_EQ( (std::vector<int> {1, 2}), keysOf(table) ) << "the order is unchanged";
    Table::iterator it = table(1);
    ASSERT_NE( table.end(), it );
    ASSERT_EQ( 1u, it->second.size() );
    EXPECT_EQ( 10, *it->second.front() ) << "the values are unchanged";
}

TEST(LRUHashTable, EvictTakesTheOldestUnreferencedValue)
{
    Table table;
    Value held = makeValue(10); // referenced elsewhere: never evicted

    table.insert(1, held);
    table.insert( 2, makeValue(20) );
    table.insert( 2, makeValue(21) );
    table.insert( 3, makeValue(30) );

    std::pair<int, Value> evicted = table.evict();
    EXPECT_EQ( 2, evicted.first );
    ASSERT_TRUE(evicted.second);
    EXPECT_EQ( 20, *evicted.second );
    EXPECT_EQ( (std::vector<int> {1, 2, 3}), keysOf(table) ) << "the key keeps its other value, and its place";
    evicted = std::pair<int, Value>();

    evicted = table.evict();
    EXPECT_EQ( 2, evicted.first );
    ASSERT_TRUE(evicted.second);
    EXPECT_EQ( 21, *evicted.second );
    EXPECT_EQ( (std::vector<int> {1, 3}), keysOf(table) ) << "the key is erased with its last value";
    EXPECT_EQ( table.end(), table(2) );

    evicted = table.evict();
    EXPECT_EQ( 3, evicted.first );
    EXPECT_EQ( (std::vector<int> {1}), keysOf(table) );
    // only key 1 is left, and its value is held by `held`
    evicted = table.evict();
    EXPECT_EQ( 0, evicted.first ) << "nothing to evict: (K(), V())";
    EXPECT_FALSE(evicted.second);
    EXPECT_EQ( 1u, table.size() );

    held.reset();
    evicted = table.evict();
    EXPECT_EQ( 1, evicted.first );
    EXPECT_EQ( 0u, table.size() );
}

TEST(LRUHashTable, EraseAndClear)
{
    Table table;

    for (int k = 1; k <= 4; ++k) {
        table.insert( k, makeValue(10 * k) );
    }
    Table::iterator three = table(3); // order 1, 2, 4, 3
    Table::iterator one = table.begin();
    ASSERT_EQ( 1, one->first );
    table.erase(one);
    EXPECT_EQ( (std::vector<int> {2, 4, 3}), keysOf(table) );
    EXPECT_EQ( 3, three->first ) << "erasing a record keeps the iterators to the others";
    EXPECT_EQ( table.end(), table(1) );
    EXPECT_EQ( 3u, table.size() );

    // erasing while iterating, as Cache::removeEntriesIf() does
    for (Table::iterator it = table.begin(); it != table.end();) {
        Table::iterator next = it;
        ++next;
        if (it->first == 4) {
            table.erase(it);
        }
        it = next;
    }
    EXPECT_EQ( (std::vector<int> {2, 3}), keysOf(table) );

    table.insert( 1, makeValue(11) );
    EXPECT_EQ( (std::vector<int> {2, 3, 1}), keysOf(table) ) << "an erased key comes back as the most recent";

    table.clear();
    EXPECT_EQ( 0u, table.size() );
    EXPECT_EQ( table.begin(), table.end() );
    EXPECT_EQ( table.end(), table(2) );
}
