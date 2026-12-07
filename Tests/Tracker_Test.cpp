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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <vector>
#include <cmath>
#include <cstdlib>
#include <random>

#include <gtest/gtest.h>

// clang-format off
#if ( ( __GNUC__ * 100) + __GNUC_MINOR__) >= 408
GCC_DIAG_OFF(maybe-uninitialized)
#endif
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
#include "Engine/Prosac.h"
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
#if ( ( __GNUC__ * 100) + __GNUC_MINOR__) >= 408
GCC_DIAG_ON(maybe-uninitialized)
#endif
// clang-format on

#include "Engine/EngineFwd.h"
#include "Engine/Transform.h"
#include "Global/GlobalDefines.h"

NATRON_NAMESPACE_USING

using namespace Robust;

static void
padd(std::vector<Point>& v,
     double x,
     double y)
{
    v.resize(v.size() + 1);
    Point& p = v.back();
    p.x = x;
    p.y = y;
}

static void
throwProsacError(ProsacReturnCodeEnum c,
                 int nMinSamples)
{
    switch (c) {
    case Robust::eProsacReturnCodeFoundModel:
        break;
    case Robust::eProsacReturnCodeInliersIsMinSamples:
        break;
    case Robust::eProsacReturnCodeNoModelFound:
        throw std::runtime_error("Could not find a model for the given correspondences.");
        break;
    case Robust::eProsacReturnCodeNotEnoughPoints: {
        std::stringstream ss;
        ss << "This model requires a minimum of ";
        ss << nMinSamples;
        ss << " correspondences.";
        throw std::runtime_error( ss.str() );
        break;
    }
    case Robust::eProsacReturnCodeMaxIterationsFromProportionParamReached:
        throw std::runtime_error("Maximum iterations computed from outliers proportion reached");
        break;
    case Robust::eProsacReturnCodeMaxIterationsParamReached:
        throw std::runtime_error("Maximum solver iterations reached");
        break;
    }
}

static void
makeMatFromVectorOfPoints(const std::vector<Point>& x,
                          Robust::Mat& M)
{
    M.resize( 2, x.size() );
    for (std::size_t i = 0; i < x.size(); ++i) {
        M(0, i) = x[i].x;
        M(1, i) = x[i].y;
    }
}

template <typename MODELTYPE>
void
runProsacForModel(const std::vector<Point>& x1,
                  const std::vector<Point>& x2,
                  int w1,
                  int h1,
                  int w2,
                  int h2,
                  typename MODELTYPE::Model* foundModel,
                  InliersVec* inliers,
                  unsigned int prosacSeed = Robust::kProsacDefaultSeed)
{
    typedef ProsacKernelAdaptor<MODELTYPE> KernelType;

    assert( x1.size() == x2.size() );
    Robust::Mat M1( 2, x1.size() ), M2( 2, x2.size() );
    for (std::size_t i = 0; i < x1.size(); ++i) {
        M1(0, i) = x1[i].x;
        M1(1, i) = x1[i].y;

        M2(0, i) = x2[i].x;
        M2(1, i) = x2[i].y;
    }
    KernelType kernel(M1, w1, h1, M2, w2, h2);
    ProsacReturnCodeEnum ret = prosac(kernel, foundModel, inliers, 0, prosacSeed);
    throwProsacError( ret, KernelType::MinimumSamples() );
}

// The two searches the tracker runs on the tracks (searchForModel() in TrackerContextPrivate.cpp):
// searchModelWithMEstimator() (the Robust model) and searchModelLS().
template <typename MODELTYPE>
void
runUserDataSearchesForModel(const std::vector<Point>& x1,
                            const std::vector<Point>& x2,
                            int w1,
                            int h1,
                            int w2,
                            int h2,
                            typename MODELTYPE::Model* mEstimatorModel,
                            typename MODELTYPE::Model* lsModel)
{
    typedef ProsacKernelAdaptor<MODELTYPE> KernelType;

    Robust::Mat M1, M2;
    makeMatFromVectorOfPoints(x1, M1);
    makeMatFromVectorOfPoints(x2, M2);
    KernelType kernel(M1, w1, h1, M2, w2, h2);
    double rms = -1.;
    EXPECT_GE( searchModelWithMEstimator(kernel, 3, mEstimatorModel, &rms), 1 );
    EXPECT_NEAR(rms, 0., 1e-6);
    rms = -1.;
    EXPECT_TRUE( searchModelLS(kernel, lsModel, &rms) );
    EXPECT_NEAR(rms, 0., 1e-6);
}

template <typename MODELTYPE>
int
Score(const typename MODELTYPE::Model & model,
      const Robust::Mat& x1,
      const Robust::Mat& x2,
      double normalizedSigma,
      InliersVec* isInlier)
{
    assert( (int)isInlier->size() == x1.cols() );

    double inlierThreshold = InlierThreshold<MODELTYPE::CODIMENSION>(normalizedSigma);
    int nbInliers = 0;
    for (std::size_t j = 0; j < isInlier->size(); ++j) {
        double error = MODELTYPE::Error( model, x1.col(j), x2.col(j) );
        if (error < inlierThreshold) {
            ++nbInliers;
            (*isInlier)[j] = true;
        } else {
            (*isInlier)[j] = false;
        }
    }

    return nbInliers;
}

TEST(ModelSearch, TranslationMinimal)
{
    const int w1 = 500;
    const int h1 = 500;
    const int w2 = 600;
    const int h2 = 600;
    const double precision = 0.01;
    std::vector<Point> x1, x2;

    padd(x1, 50, 50);
    padd(x2, 300, 100);

    Robust::Vec2 model;
    try {
        runProsacForModel<Robust::Translation2DSolver>(x1, x2, w1, h1, w2, h2, &model, 0);
    } catch (...) {
        ASSERT_TRUE(false);
    }

    EXPECT_NEAR(model(0), 250, precision);
    EXPECT_NEAR(model(1), 50, precision);
}

TEST(ModelSearch, TranslationNPoints)
{
    const int w1 = 500;
    const int h1 = 500;
    const int w2 = 600;
    const int h2 = 600;
    const double precision = 0.01;
    std::vector<Point> x1, x2;

    padd(x1, 50, 50);
    padd(x1, 50, 60);
    padd(x1, 50, 70);
    padd(x1, 50, 80);

    padd(x2, 300, 50);
    padd(x2, 300, 60);
    padd(x2, 300, 70);
    padd(x2, 300, 80);

    Robust::Vec2 model;
    try {
        runProsacForModel<Robust::Translation2DSolver>(x1, x2, w1, h1, w2, h2, &model, 0);
    } catch (...) {
        ASSERT_TRUE(false);
    }

    EXPECT_NEAR(model(0), 250, precision);
    EXPECT_NEAR(model(1), 0, precision);
}

static Robust::Vec4
makeSimilarity(double rotationDegrees,
               double scale,
               double tx,
               double ty)
{
    Robust::Vec4 r;
    double rotRadi = Transform::toRadians(rotationDegrees);
    double sinAlpha = std::sin(rotRadi);
    double cosAlpha = std::cos(rotRadi);

    r(0) = tx;
    r(1) = ty;
    r(2) = scale * sinAlpha;
    r(3) = scale * cosAlpha;

    return r;
}

static void
similarityApply(const Robust::Vec4& S,
                const Robust::Vec2& X1,
                Robust::Vec2* X2)
{
    Robust::Mat2 m;

    m(0, 0) = S(3); m(0, 1) = -S(2);
    m(1, 0) = S(2); m(1, 1) = S(3);
    Robust::Vec2 t;
    t(0) = S(0);
    t(1) = S(1);
    *X2 = (m * X1) + t;
}

static Point
similarityApply(const Robust::Vec4& S,
                const Point& x1)
{
    Robust::Vec2 p1;

    p1(0) = x1.x;
    p1(1) = x1.y;

    Robust::Vec2 p2;
    similarityApply(S, p1, &p2);
    Robust::Mat2 m;
    Point ret;
    ret.x = p2(0);
    ret.y = p2(1);

    return ret;
}

static void
computeSimilarity(int w1,
                  int h1,
                  int w2,
                  int h2,
                  const Robust::Vec4& S,
                  const std::vector<Point>& x1,
                  std::vector<Point>* x2,
                  Robust::Vec4* model,
                  InliersVec* inliers)
{
    x2->resize( x1.size() );
    for (std::size_t i = 0; i < x1.size(); ++i) {
        (*x2)[i] = similarityApply(S, x1[i]);
        {
            Robust::Vec2 x2_tmp;
            x2_tmp(0) = (*x2)[i].x;
            x2_tmp(1) = (*x2)[i].y;


            // Check that the similarity applies correctly
            Robust::Vec2 t;
            t(0) = S(0);
            t(1) = S(1);
            Robust::Vec2 cRot;
            double ccosalpha = S(3);
            double csinalpha = S(2);
            cRot(0) = ccosalpha * x1[i].x - csinalpha * x1[i].y;
            cRot(1) = csinalpha * x1[i].x + ccosalpha * x1[i].y;
            Robust::Vec2 x2err = x2_tmp - t - cRot;
            EXPECT_NEAR(x2err(0), 0., 5e-8);
            EXPECT_NEAR(x2err(1), 0., 5e-8);
        }
    }

    runProsacForModel<Robust::Similarity2DSolver>(x1, *x2, w1, h1, w2, h2, model, inliers);
}

static void
testSimilarity(const std::vector<Point>& x1)
{
    const int w1 = 500;
    const int h1 = 500;
    const int w2 = 600;
    const int h2 = 600;
    const Point iTranslation = {50, 100};
    const double iScale = 1.2;
    const double iRotation = 45.;
    const Robust::Vec4 S = makeSimilarity(iRotation, iScale, iTranslation.x, iTranslation.y);
    std::vector<Point> x2;
    Robust::Vec4 foundSimilarity;
    InliersVec inliers;

    try {
        computeSimilarity(w1, h1, w2, h2, S, x1, &x2, &foundSimilarity, &inliers);
    } catch (...) {
        ASSERT_TRUE(false);
    }

    ASSERT_TRUE( x1.size() == x2.size() );


    int originalInliers = std::accumulate(inliers.begin(), inliers.end(), 0);
    EXPECT_EQ( originalInliers, (int)x1.size() );

    Robust::Mat M1, M2;
    makeMatFromVectorOfPoints(x1, M1);
    makeMatFromVectorOfPoints(x2, M2);

    // We don't normalize when using minimal points
    double sigma = x1.size() == Robust::Similarity2DSolver::MinimumSamples() ? 1. : 1. / (double)(w1 * h1);
    std::vector<bool> isInlier( x1.size() );
    int nbInliers = Score<Robust::Similarity2DSolver>(foundSimilarity, M1, M2, sigma, &isInlier);
    EXPECT_TRUE(originalInliers == nbInliers);
    for (std::size_t i = 0; i < isInlier.size(); ++i) {
        EXPECT_TRUE(isInlier[i]);
    }
}

TEST(ModelSearch, SimilarityMinimal)
{
    std::vector<Point> x1;

    padd(x1, 50, 50);
    padd(x1, 70, 100);
    testSimilarity(x1);
}

TEST(ModelSearch, SimilarityNPoints)
{
    std::vector<Point> x1;

    padd(x1, 50, 50);
    padd(x1, 70, 100);
    padd(x1, 20, 87);
    padd(x1, 18, 10);
    padd(x1, 23, 32);
    padd(x1, 44, 75);
    testSimilarity(x1);

    // the tracker's searches, on the same outlier-free points
    const Robust::Vec4 S = makeSimilarity(45., 1.2, 50, 100);
    std::vector<Point> x2;
    for (std::size_t i = 0; i < x1.size(); ++i) {
        x2.push_back( similarityApply(S, x1[i]) );
    }
    Robust::Vec4 mEstimatorModel, lsModel;
    runUserDataSearchesForModel<Robust::Similarity2DSolver>(x1, x2, 500, 500, 600, 600, &mEstimatorModel, &lsModel);
    for (int i = 0; i < 4; ++i) {
        EXPECT_NEAR(mEstimatorModel(i), S(i), 1e-6);
        EXPECT_NEAR(lsModel(i), S(i), 1e-6);
    }
}

typedef std::mt19937 RandomNumberGenerator;
const std::uint32_t kDefaultSeed = 2000u;

static void
computeHomography(RandomNumberGenerator& rng,
                  int w1,
                  int h1,
                  int w2,
                  int h2,
                  const Robust::Mat3& H,
                  const double outliersProp,
                  std::vector<Point>& x1,
                  std::vector<Point>* x2,
                  int* nbOutliers,
                  Robust::Mat3* model,
                  InliersVec* inliers,
                  unsigned int prosacSeed)
{
    x2->resize( x1.size() );

    // Compute the x2 points from the ground truth homography using homogeneous coords.
    for (std::size_t i = 0; i < x1.size(); ++i) {
        Robust::Vec3 v;
        v(0) = x1[i].x;
        v(1) = x1[i].y;
        v(2) = 1.;
        Robust::Vec3 u = H * v;
        (*x2)[i].x = u(0);
        (*x2)[i].y = u(1);
    }

    assert(outliersProp >= 0 && outliersProp <= 1.);
    *nbOutliers = x1.size() * outliersProp;
    assert( *nbOutliers < (int)x1.size() );

    // Introduce outliers in x1, set them so that there is a better probability to have inliers in the start of the point set so that Prosac works well

    // This is the probability that a sample is a outliers, the more we reach the end, the more it increases
    *nbOutliers = 0;
    for (std::size_t i = 0; i < x1.size(); ++i) {
        double prob = (outliersProp * i) / (double)x1.size();
        double s = rng() % 100;
        bool isOutlier = s <= (prob * 100);
        if (isOutlier) {
            x1[i].x = x1[i].x + i * 5.5;
            x1[i].y = x1[i].y + 7.8;
            *nbOutliers = *nbOutliers + 1;
        }
    }

    runProsacForModel<Robust::Homography2DSolver>(x1, *x2, w1, h1, w2, h2, model, inliers, prosacSeed);
}

static void
testHomography(RandomNumberGenerator& rng,
               std::vector<Point>& x1,
               unsigned int prosacSeed = Robust::kProsacDefaultSeed)
{
    const int w1 = 500;
    const int h1 = 500;
    const int w2 = 600;
    const int h2 = 600;
    Robust::Mat3 H;

    H << 1, 0, -4,
        0, 1,  5,
        0, 0,  1;

    const double outliersProp = x1.size() == 4 ? 0. : 0.2;
    int nbOutliers;
    std::vector<Point> x2;
    Robust::Mat3 foundModel;
    InliersVec inliers;
    try {
        computeHomography(rng, w1, h1, w2, h2, H, outliersProp, x1, &x2, &nbOutliers, &foundModel, &inliers, prosacSeed);
    } catch (...) {
        ASSERT_TRUE(false);
    }

    ASSERT_TRUE( x1.size() == x2.size() );


    int nbInliers = std::accumulate(inliers.begin(), inliers.end(), 0);
    EXPECT_EQ(nbInliers, (int)x1.size() - nbOutliers);

    // Check the found model
    for (int i = 0; i < H.rows(); ++i) {
        for (int j = 0; j < H.cols(); ++j) {
            EXPECT_NEAR(H(i, j), foundModel(i, j), 1e-5);
        }
    }
}

TEST(ModelSearch, HomographyMinimal)
{
    RandomNumberGenerator rng(kDefaultSeed);
    std::vector<Point> x1;

    padd(x1, 50, 50);
    padd(x1, 240, 60);
    padd(x1, 223, 342);
    padd(x1, 13, 310);
    testHomography(rng, x1);
}

TEST(ModelSearch, HomographyNPoints)
{
    RandomNumberGenerator rng(kDefaultSeed);
    std::vector<Point> x1;
    const int n = 1000;

    x1.resize(n);

    for (int i = 0; i < n; ++i) {
        x1[i].x = rng() % 500 + 1;
        x1[i].y = rng() % 500 + 1;
    }

    // the tracker's searches, on the outlier-free points (testHomography() adds outliers to x1)
    Robust::Mat3 H;
    H << 1, 0, -4,
        0, 1,  5,
        0, 0,  1;
    std::vector<Point> x2( x1.size() );
    for (std::size_t i = 0; i < x1.size(); ++i) {
        Robust::Vec3 u = H * Robust::Vec3(x1[i].x, x1[i].y, 1.);
        x2[i].x = u(0) / u(2);
        x2[i].y = u(1) / u(2);
    }
    Robust::Mat3 mEstimatorModel, lsModel;
    runUserDataSearchesForModel<Robust::Homography2DSolver>(x1, x2, 500, 500, 600, 600, &mEstimatorModel, &lsModel);
    for (int i = 0; i < H.rows(); ++i) {
        for (int j = 0; j < H.cols(); ++j) {
            EXPECT_NEAR(H(i, j), mEstimatorModel(i, j), 1e-5);
            EXPECT_NEAR(H(i, j), lsModel(i, j), 1e-5);
        }
    }

    testHomography(rng, x1);
}

// The 7-point fundamental-matrix solver keeps the real roots of a cubic: one or three. Regression test of
// https://github.com/NatronGitHub/Natron/issues/2575 (a cubic with one real root aborted Debug builds).
TEST(ModelSearch, FundamentalCubicRoots)
{
    Robust::Vec3 sol;

    // x^3 - 1: one real root
    ASSERT_EQ( Robust::FundamentalSolver::SolvePolynomial(Robust::Vec4(1., 0., 0., -1.), &sol), 1 );
    EXPECT_NEAR(sol(0), 1., 1e-12);

    // x^3 + x - 2: one real root, 1, with a negative cube root argument (r - sqrt(Delta) < 0)
    ASSERT_EQ( Robust::FundamentalSolver::SolvePolynomial(Robust::Vec4(1., 0., 1., -2.), &sol), 1 );
    EXPECT_NEAR(sol(0), 1., 1e-12);

    // (x - 1)(x - 2)(x - 3) = x^3 - 6x^2 + 11x - 6: three real roots
    ASSERT_EQ( Robust::FundamentalSolver::SolvePolynomial(Robust::Vec4(1., -6., 11., -6.), &sol), 3 );
    std::sort( sol.data(), sol.data() + 3 );
    EXPECT_NEAR(sol(0), 1., 1e-9);
    EXPECT_NEAR(sol(1), 2., 1e-9);
    EXPECT_NEAR(sol(2), 3., 1e-9);
}

static Robust::Mat3
crossProductMatrix(const Robust::Vec3& t)
{
    Robust::Mat3 m;

    m << 0., -t(2), t(1),
        t(2), 0., -t(0),
        -t(1), t(0), 0.;

    return m;
}

// The fundamental matrix of two views of a 3D scene, from known cameras: the model search must
// find it (up to scale) in pixel coordinates, and reject the outliers. Regression test of
// https://github.com/NatronGitHub/Natron/issues/2575 (the model was returned in normalized
// coordinates, and its error was a squared distance). The two images have different, non-square
// sizes, so that a width/height or first/second image mix-up in the normalization shows.
static void
testFundamental(unsigned int prosacSeed)
{
    const int w1 = 640;
    const int h1 = 480;
    const int w2 = 720;
    const int h2 = 576;
    const int n = 200;
    const double outliersProp = 0.2;
    RandomNumberGenerator rng(kDefaultSeed);

    // Same intrinsics in both views; the second camera is rotated by 0.1 rad around the y axis and moved.
    Robust::Mat3 K;
    K << 400., 0., 250.,
        0., 400., 250.,
        0., 0., 1.;
    const double angle = 0.1;
    Robust::Mat3 R;
    R << std::cos(angle), 0., std::sin(angle),
        0., 1., 0.,
        -std::sin(angle), 0., std::cos(angle);
    const Robust::Vec3 t(-30., 5., 2.);
    // x2^T F x1 = 0 with F = K^-T [t]x R K^-1
    const Robust::Mat3 Kinv = K.inverse();
    const Robust::Mat3 F = Kinv.transpose() * crossProductMatrix(t) * R * Kinv;

    std::vector<Point> x1(n), x2(n);
    std::vector<bool> isOutlier(n, false);
    int nbOutliers = 0;
    for (int i = 0; i < n; ++i) {
        // a point at a depth of 200 to 400 in front of the first camera
        const Robust::Vec3 X( (rng() % 1000) / 10. - 50., (rng() % 1000) / 10. - 50., 200. + (rng() % 1000) / 5. );
        const Robust::Vec3 p1 = K * X;
        const Robust::Vec3 p2 = K * (R * X + t);
        x1[i].x = p1(0) / p1(2);
        x1[i].y = p1(1) / p1(2);
        x2[i].x = p2(0) / p2(2);
        x2[i].y = p2(1) / p2(2);
        // As in computeHomography(), outliers are more likely at the end, for PROSAC.
        const double prob = (outliersProp * i) / (double)n;
        if ( (rng() % 100) <= (prob * 100) ) {
            // move x2 100 pixels away from the epipolar line of x1
            const Robust::Vec3 l2 = F * Robust::Vec3(x1[i].x, x1[i].y, 1.);
            const double norm = std::sqrt( l2(0) * l2(0) + l2(1) * l2(1) );
            x2[i].x += 100. * l2(0) / norm;
            x2[i].y += 100. * l2(1) / norm;
            isOutlier[i] = true;
            ++nbOutliers;
        }
    }
    ASSERT_GT(nbOutliers, 0);

    Robust::Mat3 foundModel;
    InliersVec inliers;
    try {
        runProsacForModel<Robust::FundamentalSolver>(x1, x2, w1, h1, w2, h2, &foundModel, &inliers, prosacSeed);
    } catch (...) {
        ASSERT_TRUE(false);
    }
    ASSERT_EQ( (int)inliers.size(), n );
    for (int i = 0; i < n; ++i) {
        EXPECT_EQ(inliers[i], !isOutlier[i]) << "point " << i;
    }

    // F is defined up to scale (and sign): compare the unit-norm matrices.
    const Robust::Mat3 expected = F / F.norm();
    Robust::Mat3 found = foundModel / foundModel.norm();
    if (found.cwiseProduct(expected).sum() < 0.) {
        found = -found;
    }
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            EXPECT_NEAR(expected(i, j), found(i, j), 1e-6);
        }
    }

    // The inliers satisfy the epipolar constraint of the found model in pixel coordinates.
    for (int i = 0; i < n; ++i) {
        if (!isOutlier[i]) {
            const Robust::Vec2 a(x1[i].x, x1[i].y);
            const Robust::Vec2 b(x2[i].x, x2[i].y);
            EXPECT_NEAR(Robust::FundamentalSolver::Error(foundModel, a, b), 0., 1e-8) << "point " << i;
        }
    }
}

// PROSAC's result must not depend on a lucky draw: the homography and fundamental-matrix searches on the
// same data with ten seeds, the default one included, since the sampler was replaced
// (https://github.com/NatronGitHub/Natron/issues/2575).
static const unsigned int kProsacSeeds[] = {Robust::kProsacDefaultSeed, 0u, 1u, 2u, 3u, 7u, 42u, 1000u, 65535u, 4294967295u};

TEST(ModelSearch, HomographyNPointsSeeds)
{
    for (unsigned int seed : kProsacSeeds) {
        SCOPED_TRACE(seed);
        RandomNumberGenerator rng(kDefaultSeed);
        std::vector<Point> x1(1000);

        for (std::size_t i = 0; i < x1.size(); ++i) {
            x1[i].x = rng() % 500 + 1;
            x1[i].y = rng() % 500 + 1;
        }

        testHomography(rng, x1, seed);
    }
}

TEST(ModelSearch, FundamentalNPointsSeeds)
{
    for (unsigned int seed : kProsacSeeds) {
        SCOPED_TRACE(seed);
        testFundamental(seed);
    }
}

// PROSAC's stopping rule counts the samples without replacement: with 6 inliers out of 8 points, a sample
// of 4 is all inliers with probability 6*5*4*3 / (8*7*6*5) = 0.214, not (6/8)^4 = 0.316, so 20 samples
// are needed for a 0.99 confidence, not 13. For a large n, both give the same count.
// https://github.com/NatronGitHub/Natron/issues/2575
TEST(ModelSearch, ProsacStoppingRule)
{
    EXPECT_EQ(Robust::niter_RANSAC(0.99, 6., 8, 4), 20);
    EXPECT_EQ(Robust::niter_RANSAC(0.99, 50000., 100000, 4), 72);
    EXPECT_EQ(Robust::niter_RANSAC(0.99, 8., 8, 4), 1);        // no outlier: one sample
    EXPECT_EQ(Robust::niter_RANSAC(0.99, 3., 8, 4, 500), 500); // fewer inliers than a sample: the bound
    EXPECT_EQ(Robust::niter_RANSAC(0.99, 6., 8, 4, 10), 10);

    // Non-randomness (eq. (7) of the PROSAC paper): the n - m points outside the sample are inliers to a
    // wrong model with probability beta, B(n - m, beta): Imin = ceil(4 + 3 + sqrt(1.5 * 2.706)) = 10.
    EXPECT_EQ(Robust::Prosac_Imin(4, 10, 0.5), 10);
}

// A kernel that counts the samples prosac() draws: prosac() calls ComputeModelFromMinimumSamples(samples, ...)
// once per sample.
template <typename SOLVER>
class SampleCountingKernel
    : public ProsacKernelAdaptor<SOLVER>
{
public:
    typedef ProsacKernelAdaptor<SOLVER> Base;
    using Base::Base;
    using Base::ComputeModelFromMinimumSamples;

    void ComputeModelFromMinimumSamples(const std::vector<std::size_t> &samples,
                                        std::vector<typename Base::Model> *models) const
    {
        ++nbSamples;
        Base::ComputeModelFromMinimumSamples(samples, models);
    }

    mutable int nbSamples = 0;
};

// prosac() stops at its iteration limits and says which one it reached: exactly iMaxIter samples
// (MaxIterationsParamReached), or, with no iMaxIter (any value <= 0), exactly T_N, the count derived from
// maxOutliersProportion (MaxIterationsFromProportionParamReached). The correspondences are random, so
// that no model reaches the expected number of inliers before the limit. With few points, where the
// expected inliers are fewer than a sample, T_N stays finite: on degenerate data (every point of the
// second image the same), prosac() draws T_N samples and finds no model, instead of looping about
// 2^31 times. https://github.com/NatronGitHub/Natron/issues/2575
TEST(ModelSearch, ProsacIterationLimits)
{
    typedef SampleCountingKernel<Robust::Homography2DSolver> KernelType;
    RandomNumberGenerator rng(kDefaultSeed);
    const int n = 100;
    Robust::Mat M1(2, n), M2(2, n);

    for (int i = 0; i < n; ++i) {
        M1(0, i) = rng() % 500;
        M1(1, i) = rng() % 500;
        M2(0, i) = rng() % 500;
        M2(1, i) = rng() % 500;
    }

    Robust::Mat3 model;
    {
        // maxOutliersProportion = 1 gives T_N = INT_MAX: only iMaxIter stops the search
        KernelType kernel(M1, 500, 500, M2, 500, 500);
        kernel.maxOutliersProportion = 1.;
        kernel.iMaxIter = 5;
        EXPECT_EQ(prosac(kernel, &model), Robust::eProsacReturnCodeMaxIterationsParamReached);
        EXPECT_EQ(kernel.nbSamples, 5);
    }

    // no iMaxIter: T_N stops the search (half of the points are expected to be inliers)
    const int noMaxIter[] = {-1, 0, -2};

    for (int iMaxIter : noMaxIter) {
        SCOPED_TRACE(iMaxIter);
        KernelType kernel(M1, 500, 500, M2, 500, 500);
        kernel.maxOutliersProportion = 0.5;
        kernel.iMaxIter = iMaxIter;
        EXPECT_EQ(prosac(kernel, &model), Robust::eProsacReturnCodeMaxIterationsFromProportionParamReached);
        EXPECT_EQ(kernel.nbSamples, Robust::niter_RANSAC(kernel.probability, 50., n, 4));
    }

    {
        // 10 points, every second-image point the same: no homography; with the default
        // maxOutliersProportion (0.8), 2 inliers are expected, fewer than a sample of 4, so T_N counts 4
        const int nDeg = 10;
        Robust::Mat D1(2, nDeg), D2(2, nDeg);

        for (int i = 0; i < nDeg; ++i) {
            D1(0, i) = rng() % 500;
            D1(1, i) = rng() % 500;
            D2(0, i) = 100.;
            D2(1, i) = 200.;
        }

        KernelType kernel(D1, 500, 500, D2, 500, 500);
        EXPECT_EQ(prosac(kernel, &model), Robust::eProsacReturnCodeNoModelFound);
        EXPECT_EQ(kernel.nbSamples, Robust::niter_RANSAC(kernel.probability, 4., nDeg, 4));
    }
}
