/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * Copyright (C) 2018-2023 The Natron developers
 * Copyright (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

/*
 Random sampling for PROSAC: alea() and deal() are from Frédéric Devernay's prosac.c
 (see Prosac.h); deal() picks a random k-subset of {0,...,n-1}.
 */

#ifndef NATRON_ENGINE_ROBUSTSAMPLING_H
#define NATRON_ENGINE_ROBUSTSAMPLING_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cassert>
#include <cstddef>
#include <cstdlib> // rand
#include <vector>

NATRON_NAMESPACE_ENTER
namespace Robust
{

/* return a random number between 0 and n (0 and n included), with a uniform distribution
   reference: http://www.bourguet.org/v2/clang/random/ */
inline int alea(int n)
{
    /* The following version is often used:
       return (n+1) * rand() / (RAND_MAX + 1.0);
       But it has several issues:
       * risk of overflow if RAND_MAX == MAX_INT (but using a floating-point
       addition fixes this)
       * part of the random bits are lost if RAND_MAX is bigger than the
       biggest integer that can be represented in a double (this is not
       really a problem with 64-bits double, but could be one with 32-bits
       float or 16-bits half)
       * but most importantly, the distribution is biased if RAND_MAX+1 is
       not a multiple of n+1 (the favored values are distributed regularly
       within the interval)
    */
    if (n == 0) {
        return 0;
    }

    assert(0 < n && n <= RAND_MAX);
    int partSize =
        n == RAND_MAX ? 1 : 1 + (RAND_MAX - n) / (n + 1);
    int maxUsefull = partSize * n + (partSize - 1);
    int draw;

    do {
        draw = std::rand();
    } while (draw > maxUsefull);

    int retval = draw / partSize;
    assert(retval >= 0);
    assert(retval <= n);
    return retval;
}

inline int aleamax()
{
    return RAND_MAX;
}

/*

  deal: Choose a random k-subset of {0,1,...n-1}

  Author: Frederic Devernay, from public domain Fortran code.

  Synopsis:
  deal(int n, int k, int *a)

  Description:
  Chose a random subset of k elements from {0,1,...n-1}, and return these indices in
  increasing order in the k first elements of the a[] array.

  This function uses two different algorithms, depending on the respective values of k and n.

  If k > n/2, use a simple algorithm which picks up each sample with a probability k/n
  (RKS2 from [Nijenhuis & Wilk, p.43] or [Knuth 3.4.2]).
  If k <= n/2, use the ranksb algorithm.

  ranksb is a translation of the Fortran subroutine RANKSB which appears
  on pp 38-9, Chapter 4 of Nijenhuis & Wilk (1975) Combinatorial Algorithms, Academic Press.
  http://www.math.upenn.edu/~wilf/website/CombAlgDownld.html

  The original public domain Fortran source code is available at:
  http://www.cs.sunysb.edu/~algorith/implement/wilf/distrib/processed/
  The Fortran source code was translated using f2c, and then hand-tuned for C.

  Some comments by Gregory P. Jaxon, from
  https://groups.google.com/group/alt.math.recreational/msg/26f549d66c5de8c8

*/
/*  k << n, order(k) space & time */
inline void ranksb(int n, int k, std::vector<std::size_t> &a)
{
    assert(k <= (int)a.size());
    /* Local variables */
    int i, l, m = 0, p, r = 0, s, x, m0 = 0, ds;

    /* Function Body */
    if (k == 0) {
        return;
    }

    if (k == 1) {
        a[0] = alea(n - 1);
        return;
    }


    /* Partition [0 : n-1] into k intervals:
       Store the least element of the I'th interval in a[i] */
    for (i = 0; i < k; ++i) {
        a[i] = i * n / k;
    }

    /* Using a uniformly distributed random variable in the
       range 0 <= x < n, make k selections of x such that
       x lands in the remaining portion of some interval.
       At each successful selection, reduce the remaining
       portion of the interval by 1. */
    /* If k is close to n (say, bigger than n/2), the
       while loop may take many iterations. For this reason,
       it is better to use another algorithm in these
       situations (see deal_k_near_n() below). */
    for (i = 0; i < k;  ++i) {
        do {
            x = alea(n - 1) + 1;
            l = (x * k - 1) / n;
            // l is the choosen index in a.
            // a vector has size k.
            // x <= n ensures that l < k:
            // x == n:
            //   l = (n*k-1)/n < n*k/n (=k)
            // x == n+1:
            //   l = ((n+1) * k - 1 ) /n
            //     = (n*k + (k-1))/n >= n*k/n (=k)
            assert(l < k);
        } while ((std::size_t)x <= a[l]);

        ++a[l];
    }

    /* Collect the least elements of any interval which
       absorbed a selection in the previous step into the
       low-order indices of a. */
    p = -1;

    for (i = 0; i < k; ++i) {
        m = a[i];
        a[i] = 0;

        if (m != i * n / k) {
            /* A non-empty partition */
            ++p;
            a[p] = m;
        }
    }

    /* Allocate space for each non-empty partition starting
       from the high-order indices.  At the last position
       in each partition's segment, store the interval index
       of the partitions's successor. */
    s = k - 1;

    for (; p >= 0; p--) {
        l = (a[p] * k - 1) / n;
        ds = a[p] - l * n / k;
        a[p] = 0;
        a[s] = l + 1;
        s -= ds;
    }

    for (l = k - 1; l >= 0; l--) {
        /* ranksb each of the sub-problems */
        x = a[l];

        if (x != 0) {
            /* Start a new bin */
            r = l;
            m0 = (x - 1) * n / k;
            m = x * n / k - m0;
            /* The order of arithmetic operations is important!
               The same rounding errors must be produced in each
               computation of a boundary. */
        }

        /* m0 is the least element of the current (l'th)
           interval.  m is the count of the number of
           unselected members of the interval. */
        x = m0 + alea(m - 1);
        assert(x >= 0 && x < n);

        /* Bubble Merge the (x-base_l)'th unselected member
           of the current interval into the current interval's
           segment (a [l..r]). */

        i = l;

        while (i < r && (std::size_t)x >= a[i + 1]) {
            a[i] = a[i + 1];
            ++x;
            ++i;
        }

        assert(x >= 0 && x < n);
        a[i] = x;
        --m;
    }
} /* ranksb_ */

/* k near n, o(n) time, o(k) space (first loop is algorithm RKS2, Nijenhuis & Wilk p 43) */
inline void deal_k_near_n(int n, int k, std::vector<std::size_t> &a)
{
    assert(k <= (int)a.size());

    /* Warning: modifies k and n */
    /* Algorithm: go though all candidates from n-1 to 0, and pick each one with probability k/n */
    while ((n > k) && (k > n / 2)) {
        /* each number has probability k/n of being picked up */
        if (k > alea(n - 1)) {
            /* pick this one up */
            k--;
            n--;
            a[k] = n;
        } else {
            /* don't pick this one */
            n--;
        }
    }

    if (n == k) {
        /* we've got k numbers to sample from a set of k, easy... */
        for (n = n - 1; n >= 0; n--) {
            a[n] = n;
        }

        k = 0;
    }

    if (k > 0) {
        assert(k <= n / 2);
        ranksb(n, k, a);                /* reduced to ranksb */
    }
}

/* k near n, o(n) time, o(k) space */
inline void deal(int n, int k, std::vector<std::size_t> &a)
{
    assert(k <= n);
    assert(k <= (int)a.size());

    if (k <= n / 2) {
        ranksb(n, k, a);
    } else {
        deal_k_near_n(n, k, a);
    }
}

} // namespace Robust
NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_ROBUSTSAMPLING_H
