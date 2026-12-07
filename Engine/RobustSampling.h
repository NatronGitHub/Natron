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

#ifndef NATRON_ENGINE_ROBUSTSAMPLING_H
#define NATRON_ENGINE_ROBUSTSAMPLING_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstddef>
#include <random>
#include <stdexcept>
#include <vector>

// Random sampling for the robust estimator (Engine/Prosac.h). This is an original implementation for
// Natron, written from a behavioural specification.

NATRON_NAMESPACE_ENTER

namespace Robust
{
/**
 * @brief Draws a uniformly random subset of k distinct indices out of {0, ..., n-1} into a[0], ..., a[k-1].
 *
 * Every k-subset is equally likely, and successive calls with the same engine are independent draws.
 * The indices are written in no particular order. a[k] and beyond are not touched, and a is never resized.
 * k == 0 writes nothing.
 *
 * The caller owns the random engine (any C++ uniform random bit generator, e.g. std::mt19937), so that
 * concurrent calls with different engines are race-free and a fixed seed gives reproducible results for a
 * given C++ standard library (the algorithm of std::uniform_int_distribution is implementation-defined).
 *
 * It uses Robert Floyd's sampling algorithm: O(k^2) time, no allocation, independent of n, so any n up to
 * INT_MAX works.
 *
 * Preconditions: 0 <= k <= n and a.size() >= k. A violation is a programming error: deal() then throws
 * std::invalid_argument before writing anything, in every build.
 */
template <class URBG>
void
deal(int n,
     int k,
     std::vector<std::size_t> &a,
     URBG& rng)
{
    const bool valid = (k >= 0) && (n >= k) && (a.size() >= static_cast<std::size_t>(k));

    if (!valid) {
        throw std::invalid_argument("Robust::deal: requires 0 <= k <= n and a.size() >= k");
    }

    // Floyd: for j = n-k, ..., n-1, draw t uniformly in [0, j]; take t if it is new, else take j
    // (j cannot have been taken yet, since every earlier value is < j).
    int i = 0;

    for (int j = n - k; j < n; ++j, ++i) {
        std::uniform_int_distribution<int> dist(0, j);
        const std::size_t t = static_cast<std::size_t>(dist(rng));
        bool taken = false;

        for (int l = 0; l < i; ++l) {
            if (a[l] == t) {
                taken = true;
                break;
            }
        }

        a[i] = taken ? static_cast<std::size_t>(j) : t;
    }
}
} // namespace Robust

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_ROBUSTSAMPLING_H
