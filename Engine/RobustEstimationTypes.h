// Copyright (c) 2007, 2008 libmv authors.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to
// deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
// sell copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
// IN THE SOFTWARE.

// Copyright (c) 2012, 2013 Pierre MOULON.

// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// Eigen types and helpers of the robust estimation code (Prosac.h and its solvers),
// copied from numeric/numeric.h of the openMVG copy that Natron bundled in libs/openMVG
// (https://github.com/openMVG/openMVG, MPL 2.0), which has them from libmv (MIT notice above).

#ifndef NATRON_ENGINE_ROBUSTESTIMATIONTYPES_H
#define NATRON_ENGINE_ROBUSTESTIMATIONTYPES_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstddef>
#include <vector>

#include <Eigen/Core>

NATRON_NAMESPACE_ENTER
namespace Robust
{

typedef Eigen::MatrixXd Mat;
typedef Eigen::VectorXd Vec;
typedef Eigen::Vector2d Vec2;
typedef Eigen::Vector3d Vec3;
typedef Eigen::Vector4d Vec4;
typedef Eigen::Matrix<double, 9, 1> Vec9;
typedef Eigen::Matrix2d Mat2;
typedef Eigen::Matrix3d Mat3;

// For each point in the original points, whether it is an inlier or not.
// This vector should always have the same size as the original data.
typedef std::vector<bool> InliersVec;

template<typename T>
inline T Square(T x)
{
    return x * x;
}

/// Extract the columns of A given by the indices in columns.
template <typename TMat, typename TCols>
TMat ExtractColumns(const TMat &A, const TCols &columns)
{
    TMat compressed(A.rows(), columns.size());

    for (std::size_t i = 0; i < static_cast<std::size_t>(columns.size()); ++i) {
        compressed.col(i) = A.col(columns[i]);
    }

    return compressed;
}

} // namespace Robust
NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_ROBUSTESTIMATIONTYPES_H
