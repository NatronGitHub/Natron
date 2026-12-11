/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#ifndef NATRON_ENGINE_LRUCACHE_H
#define NATRON_ENGINE_LRUCACHE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

//
//Copyright (c) 2010-2011, Tim Day <timday@timday.com>
//
//Permission to use, copy, modify, and/or distribute this software for any
//purpose with or without fee is hereby granted, provided that the above
//copyright notice and this permission notice appear in all copies.
//
//THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
//WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
//MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
//ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
//WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
//ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
//OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

#include <cstddef>
#include <list>
#include <unordered_map>
#include <utility>


/**@brief The LRU cache used by Natron's caches: a list of records (a key and its list of values), from the least to the
 * most recently used, and a hash table from the keys to the records. Lookups, insertions, erasures and moves to the most
 * recent end take constant (average) time. The iterators go from the least to the most recently used key; they stay
 * valid until their record is erased.
 **/
template <typename K, typename V>
class LRUHashTable
{
public:
    typedef K key_type;
    typedef std::list<V> value_type;
    typedef std::list<std::pair<const key_type, value_type> > container_type;
    typedef typename container_type::iterator iterator;
    typedef typename container_type::const_iterator const_iterator;

    // Find the record of k and make it the most recently used one; end() if there is none.
    iterator operator()(const key_type & k)
    {
        typename IndexType::iterator found = _index.find(k);
        if ( found == _index.end() ) {
            return _records.end();
        }
        _records.splice(_records.end(), _records, found->second);

        return found->second;
    }

    void erase(iterator it)
    {
        _index.erase(it->first);
        _records.erase(it);
    }

    iterator begin() { return _records.begin(); }

    iterator end() { return _records.end(); }

    const_iterator begin() const { return _records.begin(); }

    const_iterator end() const { return _records.end(); }

    // Add the record (k, list) as the most recently used one, unless k already has one: that record is left unchanged.
    void insert(const key_type & k,
                const value_type& list)
    {
        if ( _index.find(k) == _index.end() ) {
            append(k, list);
        }
    }

    // Append v to the values of k, and make k the most recently used key.
    void insert(const key_type & k,
                const V & v)
    {
        iterator found = this->operator ()(k);
        if ( found != _records.end() ) {
            found->second.push_back(v);
        } else {
            append( k, value_type(1, v) );
        }
    }

    void clear()
    {
        _index.clear();
        _records.clear();
    }

    // Remove and return the least recently used value that nothing else references (use_count() == 1), erasing its
    // key once it has no value left. (K(), V()) if every value is referenced elsewhere.
    std::pair<key_type, V> evict()
    {
        for (iterator it = _records.begin(); it != _records.end(); ++it) {
            value_type & values = it->second;
            for (typename value_type::iterator it2 = values.begin(); it2 != values.end(); ++it2) {
                if (it2->use_count() == 1) {
                    std::pair<key_type, V> ret = std::make_pair(it->first, *it2);
                    values.erase(it2);
                    if ( values.empty() ) {
                        erase(it);
                    }

                    return ret;
                }
            }
        }

        return std::make_pair( key_type(), V() );
    }

    // The number of keys
    std::size_t size() const
    {
        return _records.size();
    }

private:
    typedef std::unordered_map<key_type, iterator> IndexType;

    void append(const key_type & k,
                const value_type & list)
    {
        iterator it = _records.emplace(_records.end(), k, list);
        try {
            _index.emplace(k, it);
        } catch (...) {
            _records.erase(it); // keep the list and the index in sync
            throw;
        }
    }

    container_type _records; // least recently used first
    IndexType _index;
};

#endif // ifndef NATRON_ENGINE_LRUCACHE_H
