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

// Functional tests of Robust::deal (Engine/RobustSampling.h), the random k-subset sampler of the PROSAC
// estimator: range, distinctness, untouched tail, uniformity, large n, determinism, thread safety and
// invalid input. All engines have fixed seeds, so the tests are deterministic. The sampler replaced the
// one of the bundled openMVG copy: https://github.com/NatronGitHub/Natron/issues/2575

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstddef>
#include <map>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include "Engine/RobustSampling.h"

NATRON_NAMESPACE_USING

namespace
{
const std::size_t kSentinel = static_cast<std::size_t>(-1);

// True if a[0..k) are distinct and in [0, n).
bool
isValidSubset(const std::vector<std::size_t> &a,
              int n,
              int k)
{
    std::vector<std::size_t> s(a.begin(), a.begin() + k);

    std::sort(s.begin(), s.end());

    for (int i = 0; i < k; ++i) {
        if (s[i] >= static_cast<std::size_t>(n)) {
            return false;
        }

        if ((i > 0) && (s[i] == s[i - 1])) {
            return false;
        }
    }

    return true;
}

// Draws `draws` k-subsets of {0..n-1} (n <= 16) and returns the chi-square statistic of their frequencies
// against the uniform distribution over the C(n, k) subsets; *numSubsets receives the number of distinct
// subsets seen.
double
subsetChiSquare(int n,
                int k,
                int draws,
                unsigned seed,
                std::size_t *numSubsets)
{
    std::mt19937 rng(seed);
    std::vector<std::size_t> a(k);
    std::map<unsigned, int> counts;

    for (int d = 0; d < draws; ++d) {
        Robust::deal(n, k, a, rng);
        unsigned mask = 0;

        for (int i = 0; i < k; ++i) {
            mask |= 1u << a[i];
        }

        ++counts[mask];
    }

    double binom = 1.;

    for (int i = 0; i < k; ++i) {
        binom = binom * (n - i) / (i + 1);
    }

    const double expected = draws / binom;
    double chi2 = 0.;

    for (std::map<unsigned, int>::const_iterator it = counts.begin(); it != counts.end(); ++it) {
        const double diff = it->second - expected;
        chi2 += diff * diff / expected;
    }

    // subsets never drawn contribute `expected` each
    chi2 += (binom - counts.size()) * expected;
    *numSubsets = counts.size();

    return chi2;
}
} // anon namespace

// The first k values are distinct and in [0, n); the tail and the size are untouched;
// k == 0 writes nothing.
TEST(RobustSampling, RangeDistinctTail)
{
    const std::pair<int, int> cases[] = {
        {0, 0}, {1, 0}, {1, 1}, {2, 1}, {5, 5}, {7, 6}, {7, 7}, {20, 4}, {1000, 7}, {1000, 999}
    };
    std::mt19937 rng(1u);

    for (const std::pair<int, int> &c : cases) {
        const int n = c.first;
        const int k = c.second;
        const int draws = (n >= 1000 && k > 100) ? 50 : 2000;

        for (int d = 0; d < draws; ++d) {
            std::vector<std::size_t> a(k + 2, kSentinel);
            Robust::deal(n, k, a, rng);
            ASSERT_EQ(static_cast<std::size_t>(k + 2), a.size());
            ASSERT_TRUE(isValidSubset(a, n, k)) << "n=" << n << " k=" << k;
            ASSERT_EQ(kSentinel, a[k]) << "n=" << n << " k=" << k;
            ASSERT_EQ(kSentinel, a[k + 1]) << "n=" << n << " k=" << k;
        }
    }
}

// With k == n, deal() gives a permutation of {0, ..., n-1}.
TEST(RobustSampling, FullDrawIsPermutation)
{
    std::mt19937 rng(2u);

    for (int n = 1; n <= 12; ++n) {
        for (int d = 0; d < 100; ++d) {
            std::vector<std::size_t> a(n);
            Robust::deal(n, n, a, rng);
            std::sort(a.begin(), a.end());

            for (int i = 0; i < n; ++i) {
                ASSERT_EQ(static_cast<std::size_t>(i), a[i]);
            }
        }
    }
}

// Every k-subset is equally likely (chi-square test, threshold at p ~ 1e-6), for a middle k,
// k == 1 and k == n - 1.
TEST(RobustSampling, UniformSubsets)
{
    std::size_t numSubsets = 0;

    // n = 6, k = 3: 20 subsets, 19 degrees of freedom (p = 1e-6 at chi2 ~ 61)
    double chi2 = subsetChiSquare(6, 3, 200000, 3u, &numSubsets);
    EXPECT_EQ(20u, numSubsets);
    EXPECT_LT(chi2, 61.);

    // n = 6, k = 1: 6 subsets, 5 degrees of freedom (p = 1e-6 at chi2 ~ 36)
    chi2 = subsetChiSquare(6, 1, 60000, 4u, &numSubsets);
    EXPECT_EQ(6u, numSubsets);
    EXPECT_LT(chi2, 36.);

    // n = 6, k = 5: 6 subsets, 5 degrees of freedom
    chi2 = subsetChiSquare(6, 5, 60000, 5u, &numSubsets);
    EXPECT_EQ(6u, numSubsets);
    EXPECT_LT(chi2, 36.);
}

// For n = 1000, k = 7, each index is included with frequency close to k / n (within 6 standard
// deviations), the first and last indices included.
TEST(RobustSampling, InclusionProbability)
{
    const int n = 1000;
    const int k = 7;
    const int draws = 200000;
    std::mt19937 rng(6u);
    std::vector<std::size_t> a(k);
    std::vector<int> counts(n, 0);

    for (int d = 0; d < draws; ++d) {
        Robust::deal(n, k, a, rng);

        for (int i = 0; i < k; ++i) {
            ++counts[a[i]];
        }
    }

    const double p = static_cast<double>(k) / n;
    const double expected = draws * p;
    const double sigma = std::sqrt(draws * p * (1. - p));

    for (int i = 0; i < n; ++i) {
        EXPECT_LT(std::fabs(counts[i] - expected), 6. * sigma) << "index " << i;
    }
}

// An n beyond the C library's RAND_MAX, up to INT_MAX, is handled without O(n) work.
TEST(RobustSampling, LargeN)
{
    const int ns[] = { 32768, 100000, INT_MAX };
    const int k = 7;
    std::mt19937 rng(7u);
    std::vector<std::size_t> a(k);
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    bool aboveRandMax = false;

    for (int n : ns) {
        for (int d = 0; d < 10000; ++d) {
            Robust::deal(n, k, a, rng);
            ASSERT_TRUE(isValidSubset(a, n, k)) << "n=" << n;

            if (a[0] > 32767) {
                aboveRandMax = true;
            }
        }
    }

    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    EXPECT_TRUE(aboveRandMax);
    EXPECT_LT(seconds, 1.);
}

// The same seed gives the same sequence of subsets, a different seed a different one.
TEST(RobustSampling, Determinism)
{
    const int n = 1000;
    const int k = 7;
    std::mt19937 rng1(8u), rng2(8u), rng3(9u);
    std::vector<std::size_t> a1(k), a2(k), a3(k);
    bool differs = false;

    for (int d = 0; d < 100; ++d) {
        Robust::deal(n, k, a1, rng1);
        Robust::deal(n, k, a2, rng2);
        Robust::deal(n, k, a3, rng3);
        ASSERT_EQ(a1, a2);

        if (a1 != a3) {
            differs = true;
        }
    }

    EXPECT_TRUE(differs);
}

// Concurrent calls, each thread with its own engine, give valid subsets (also meant to run
// under ThreadSanitizer).
TEST(RobustSampling, Concurrent)
{
    const int numThreads = 8;
    std::atomic<int> failures(0);
    std::vector<std::thread> threads;

    for (int t = 0; t < numThreads; ++t) {
        threads.emplace_back([t, &failures]() {
            std::mt19937 rng(100u + t);
            std::vector<std::size_t> a(8, kSentinel);

            for (int d = 0; d < 20000; ++d) {
                const int n = 7 + d % 1000;
                const int k = 1 + (d + t) % 7;
                a.assign(8, kSentinel);
                Robust::deal(n, k, a, rng);

                if (!isValidSubset(a, n, k) || (a[7] != kSentinel)) {
                    ++failures;
                }
            }
        });
    }

    for (std::thread& th : threads) {
        th.join();
    }

    EXPECT_EQ(0, failures.load());
}

// Invalid input throws std::invalid_argument and leaves the vector unchanged, in every build.
TEST(RobustSampling, InvalidInput)
{
    std::mt19937 rng(10u);
    std::vector<std::size_t> a(3, kSentinel);
    const std::vector<std::size_t> orig = a;

    EXPECT_THROW(Robust::deal(2, 3, a, rng), std::invalid_argument);   // k > n
    EXPECT_EQ(orig, a);
    EXPECT_THROW(Robust::deal(10, 4, a, rng), std::invalid_argument);  // a.size() < k
    EXPECT_EQ(orig, a);
    EXPECT_THROW(Robust::deal(10, -1, a, rng), std::invalid_argument); // k < 0
    EXPECT_EQ(orig, a);
    EXPECT_THROW(Robust::deal(-1, 0, a, rng), std::invalid_argument);  // n < 0
    EXPECT_EQ(orig, a);
}
