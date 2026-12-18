// Copyright (c) 2012, 2013 Pierre MOULON.

// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// The kernel that prosac() (Prosac.h) runs on a solver of RobustSolvers.h: data
// normalization, model fitting on samples, inlier scoring, M-estimator and least squares.
// Natron's tracker code, written for Natron (2016) on the model of openMVG's
// robust estimation code (https://github.com/openMVG/openMVG, MPL 2.0), and moved
// here from the openMVG copy that Natron bundled in libs/openMVG.

#ifndef NATRON_ENGINE_PROSACKERNELADAPTOR_H
#define NATRON_ENGINE_PROSACKERNELADAPTOR_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <vector>
#include <cassert>
#include <cmath>
#include <cfloat>
#include <algorithm>
#include <numeric>

#include <Eigen/Core>

#include "Engine/RobustEstimationTypes.h"
#include "Engine/RobustSolvers.h"

NATRON_NAMESPACE_ENTER
namespace Robust
{

/// compute the value of the median element of the first n elements of an array
/// get median in O(n) in the average case. Worst case is quadratic (O(n^2)).
/// Similar to quicksort, but throw away useless "half" at each iteration.
/// Warning: modifies the input array.
/// Note: the Blum-Floyd-Pratt-Rivest-Tarjan (BFPRT) "Median of medians"
/// algorithm gives worst-case O(n) time, but it's much slower.
/// the order of the n first elements in the input array (parameter arr) is changed by this function
inline double Median(Vec &arr, int n)
{
    int low, high ;
    int median;
    int middle, ll, hh;

    low = 0 ;
    high = n - 1 ;
    median = n / 2; //(low + high) / 2;

    for (;;) {
        if (high <= low) { /* One element only */
            double ret_value = arr[median];
            return ret_value;
        }

        if (high == low + 1) {  /* Two elements only */
            if (arr[low] > arr[high]) {
                std::swap(arr[low], arr[high]) ;
            }

            double ret_value = arr[median];
            return ret_value;
        }

        /* Find median of low, middle and high items; swap into position low */
        middle = (low + high + 1) / 2; //(low + high) / 2;

        if (arr[middle] > arr[high]) {
            std::swap(arr[middle], arr[high]) ;
        }

        if (arr[low] > arr[high]) {
            std::swap(arr[low], arr[high]) ;
        }

        if (arr[middle] > arr[low]) {
            std::swap(arr[middle], arr[low]) ;
        }

        /* Swap low item (now in position middle) into position (low+1) */
        std::swap(arr[middle], arr[low + 1]) ;

        /* Nibble from each end towards middle, swapping items when stuck */
        ll = low + 1;
        hh = high;

        for (;;) {
            do {
                ++ll;
            } while (arr[low] > arr[ll]) ;

            do {
                --hh;
            } while (arr[hh]  > arr[low]) ;

            if (hh < ll) {
                break;
            }

            std::swap(arr[ll], arr[hh]) ;
        }

        /* Swap middle item (in position low) back into correct position */
        std::swap(arr[low], arr[hh]) ;

        /* Re-set active partition */
        if (hh <= median) {
            low = ll;
        }

        if (hh >= median) {
            high = hh - 1;
        }
    }
}

/// compute sigma_MAD from the first n elements of an error vector
/// the input array (parameter arr) is changed by this function
/// reference on sigmaMAD: http://en.wikipedia.org/wiki/Median_absolute_deviation
inline double SigmaMAD(Vec &arr, int n)
{
    double dMedian = Median(arr, n);

    for (int i = 0; i < n; ++i) {
        // the order of the elements of arr were change by the previous call to Median,
        // but they are still all there, let's reuse them.
        arr[i] = std::abs(dMedian - arr[i]);
    }

    return 1.4826 * Median(arr, n);
}

/// compute sigma_MAD from the inliers (indicated by the dataInliers argument) of an error vector.
/// reference on sigmaMAD: http://en.wikipedia.org/wiki/Median_absolute_deviation
inline double SigmaMAD(const Vec &errors, const InliersVec &inliers)
{
    const int n = (int)inliers.size(); // the dataset size
    Vec errorsMAD(n);
    int j = 0;

    for (int i = 0; i < n; ++i) {
        if (inliers[i]) {
            errorsMAD[j] = errors[i];
            ++j;
        }
    }

    return SigmaMAD(errorsMAD, j); // only consider the j first elts of errorsMAD
}




///
/**
 * @brief A Kernel to be passed to the prosac() function as template parameter. Note that
 * This kernel adapter is working for translation, similarity, homothety, affine, homography, fundamental matrix estimation.
 * The x1 and x2 set of points must have the same number of points
 **/
template <typename SolverArg>
class ProsacKernelAdaptor
{
public:


    typedef SolverArg Solver;
    typedef typename Solver::Model Model;

    ProsacKernelAdaptor(const Mat &x1, int w1, int h1,
                        const Mat &x2, int w2, int h2,
                        double sigma = 1. // Estimated noise on points position in pixels, this will be normalized to w1,h1 size
                       )
        : _x1(x1)
        , _x2(x2)
        , _w1(w1)
        , _h1(h1)
        , _w2(w2)
        , _h2(h2)
        , _scale( Solver::NormalizationScale(w1, h1) )
        , beta(0.01)
        , inlierThreshold(0.)
        , maxOutliersProportion(0.8)
        , iMaxIter(-1)
        , iMaxLOIter(-1)
        , eta0(0.05)
        , probability(0.99)
    {
        assert(2 == x1.rows());
        assert(x1.rows() == x2.rows());
        assert(x1.cols() == x2.cols());

        Solver::Normalize(&_x1, &_x2, w1, h1, w2, h2);

        assert(w1 != 0 && h1 != 0 && w2 != 0 && h2 != 0);

        double normalizedSigma = ScalarNormalize(sigma);

        inlierThreshold = InlierThreshold<Solver::CODIMENSION>(normalizedSigma);
        // the threshold and the image size in the same (normalized) units
        beta = Solver::Beta( inlierThreshold, ScalarNormalize(w1), ScalarNormalize(h1) );
    }

    static std::size_t MinimumSamples()
    {
        return Solver::MinimumSamples();
    }

    static std::size_t MaximumModels()
    {
        return Solver::MaximumModels();
    }


    // A distance in pixels in normalized units, the units of Solver::Normalize()
    double ScalarNormalize(double v) const
    {
        return v * _scale;
    }

    double ScalarUnormalize(double v) const
    {
        return v / _scale;
    }

    void Unnormalize(Model* model) const
    {
        // Unnormalize model from the computed conditioning.
        Solver::Unnormalize(model, _w1, _h1);
    }


    /**
     * @brief The number of samples to test on
     **/
    std::size_t NumSamples() const
    {
        return (std::size_t)_x1.cols();
    }

    double getProsacBetaParam() const
    {
        return beta;
    }

    /**
     * @brief Computes possible models out of the given samples. The number of samples should be at least of MinimumSamples.
     **/
    void ComputeModelFromMinimumSamples(const std::vector<size_t> &samples, std::vector<Model> *models) const
    {
        const Mat x1 = ExtractColumns(_x1, samples);
        const Mat x2 = ExtractColumns(_x2, samples);
        Solver::ComputeModelFromMinimumSamples(x1, x2, models);
    }

    // Convenience function to call when they are a number of samples equal to MinmumSamples()
    // Do not call if you have more samples
    void ComputeModelFromMinimumSamples(std::vector<Model> *models) const
    {
        assert(_x1.cols() == (int)MinimumSamples());
        Solver::ComputeModelFromMinimumSamples(_x1, _x2, models);
    }

    // Computes a model from N samples with input weights. This is to be called only when there are
    // more samples than the minmum samples count
    int ComputeModelFromNSamples(const Mat& x1, const Mat& x2, const Vec& weights, Model* model) const
    {
        assert(_x1.cols() > (int)MinimumSamples());
        return Solver::ComputeModelFromNSamples(x1, x2, weights, model);
    }

    // Computes a model from N samples. This is to be called only when there are
    // more samples than the minmum samples count
    int ComputeModelFromAllSamples(Model* model) const
    {
        Vec weights(_x1.cols(), 1);
        weights.setOnes();
        assert(_x1.cols() > (int)MinimumSamples());
        return Solver::ComputeModelFromNSamples(_x1, _x2, weights, model);
    }

    /**
     * @brief Computes the inliers over all samples for the given model that has been previously computed with ComputeModelFromMinimumSamples()
     **/
    int ComputeInliersForModel(const Model & model, InliersVec* isInlier, double* RMS = 0) const
    {
        assert((int)isInlier->size() == _x1.cols());

        int nbInliers = 0;

        if (RMS) {
            *RMS = 0.;
        }

        for (std::size_t j = 0; j < isInlier->size(); ++j) {
            double error = Solver::Error(model, _x1.col(j), _x2.col(j));

            if (error < inlierThreshold) {
                ++nbInliers;
                (*isInlier)[j] = true;

                if (RMS) {
                    const double f = FittingError( model, (int)j );
                    *RMS += f * f;
                }
            } else {
                (*isInlier)[j] = false;
            }
        }

        if (RMS) {
            *RMS = nbInliers > 0 ? std::sqrt(*RMS / nbInliers) : 0.;
        }

        return nbInliers;
    }

    /// The error of model on sample j that the fitting error (ComputeInliersForModel(), RMSError(),
    /// RobustRMSError()) reports, in normalized units: the distance between model(x1) and x2
    /// (Solver::TransferError()). The inliers and the weights come from the solver's error.
    double FittingError(const Model& model, int j) const
    {
        return Solver::TransferError( model, _x1.col(j), _x2.col(j) );
    }

    /**
     * @brief The Fitting Error that the Tracker of Natron 2.5.0 reported for these samples, in pixels, which a
     * Tracker 1 (kTrackerNodeMajorVersion1, created by the projects and PyPlugs of Natron 2.5) reports, so that their
     * Warn If Error Is Above warns as it did. From v2.5.0's searchModelLS(), searchModelWithMEstimator(),
     * MEstimatorIterationFromErrors() and ScalarUnormalize() (libs/openMVG/openMVG/robust_estimation/
     * robust_estimator_Prosac.hpp and robust_estimator_ProsacKernelAdaptator.hpp):
     * - the errors are the solver's (Solver::Error(), which splits the distance between the two images), of the
     *   least-squares model on all the samples, or of the minimal model when there are only the minimal samples;
     * - with robust off, or the minimal samples, it is the RMS over the samples within the inlier threshold of 2.5
     *   (a noise of 1 pixel, normalized by 2 / w1). Natron 2.5 gave NaN when no sample was within it, and never
     *   warned: this gives the RMS over all the samples then, the one departure from 2.5. Every error is then at
     *   least that inlier threshold, about 2.45 pixels once converted, so the frame warns when Warn If Error Is
     *   Above is at most about 2.45 (its default 1 included), and not above that;
     * - with robust on, it is the M-estimator RMS of 2.5, sqrt(sum(w e^2) / (n sum(w))) over the n samples, with the
     *   weights w = sqrt(cost(e)) / e of the Pseudo-Huber cost at the scale sigma_MAD of the errors (1 if e is 0),
     *   and 0 if sigma_MAD is 0 (2.5 left it at 0);
     * - 2.5 converted every solver's errors to pixels with w1 / 2 pixels per normalized unit.
     **/
    double Natron25FittingError(bool robust) const
    {
        const int n = (int)_x1.cols();
        const double threshold = InlierThreshold<Solver::CODIMENSION>(2. / _w1);
        Model model;
        if ( n == (int)MinimumSamples() ) {
            // the first model with the most inliers (v2.5.0 searchModel_minimalSamples())
            std::vector<Model> models;
            Solver::ComputeModelFromMinimumSamples(_x1, _x2, &models);
            if ( models.empty() ) {
                return 0.;
            }
            int bestCount = 0;
            model = models[0];
            for (const Model& m : models) {
                const int count = Natron25InliersCount(m, threshold);
                if (count > bestCount) {
                    bestCount = count;
                    model = m;
                }
            }
            robust = false;
        } else if ( ComputeModelFromAllSamples(&model) != 1 ) {
            return 0.;
        }
        double rms = 0.;
        if (robust) {
            Vec errors(n);
            for (int i = 0; i < n; ++i) {
                errors(i) = Solver::Error( model, _x1.col(i), _x2.col(i) );
            }
            const double sigmaMAD = SigmaMAD( errors, InliersVec(n, true) );
            if (sigmaMAD > 0.) {
                const double b = InlierThreshold<Solver::CODIMENSION>(sigmaMAD);
                double sumWE2 = 0.;
                double sumW = 0.;
                for (int i = 0; i < n; ++i) {
                    const double d = std::abs( errors(i) );
                    const double cost = 2 * (b * b) * (std::sqrt(1 + (d / b) * (d / b) ) - 1.);
                    const double w = (d == 0. || cost <= 0.) ? 1. : std::sqrt(cost) / d;
                    sumWE2 += errors(i) * errors(i) * w;
                    sumW += w;
                }
                rms = std::sqrt( sumWE2 / (n * sumW) );
            }
        } else {
            double sumInliers = 0.;
            double sumAll = 0.;
            int nInliers = 0;
            for (int i = 0; i < n; ++i) {
                const double e = Solver::Error( model, _x1.col(i), _x2.col(i) );
                sumAll += e * e;
                if (e < threshold) {
                    sumInliers += e * e;
                    ++nInliers;
                }
            }
            rms = (nInliers > 0) ? std::sqrt(sumInliers / nInliers) : std::sqrt(sumAll / n);
        }

        return rms * (_w1 / 2.);
    }

    /// The root mean square of the fitting errors of model on all the samples (normalized units)
    double RMSError(const Model& model) const
    {
        const int n = (int)_x1.cols();
        double sum = 0.;

        for (int j = 0; j < n; ++j) {
            const double error = FittingError(model, j);
            sum += error * error;
        }

        return n > 0 ? std::sqrt(sum / n) : 0.;
    }

    /// The robust counterpart of RMSError(), for the M-estimator: the weighted root mean square of the fitting errors
    /// of model on the inliers, sqrt(sum(w e^2) / sum(w)), with the weights that the M-estimator gives the squared
    /// errors (WeightsPseudoHuberFromErrors()): w = cost(e) / e^2 for the Pseudo-Huber cost at the scale sigma_MAD of
    /// the errors, which is 1 for an error small compared with the scale and decreases as the error grows, so that an
    /// outlier, which the M-estimator down-weights, counts less. Equal errors give their RMS, whatever the scale; with
    /// sigma_MAD = 0 (at least half of the errors are equal) every weight is 1.
    double RobustRMSError(const Model& model, const InliersVec& inliers) const
    {
        const int n = (int)inliers.size();
        Vec errors(n);

        for (int i = 0; i < n; ++i) {
            errors(i) = inliers[i] ? Solver::Error(model, _x1.col(i), _x2.col(i)) : 0.;
        }
        // the weights come from the solver's errors, as in the M-estimator
        const double b = InlierThreshold<Solver::CODIMENSION>( SigmaMAD(errors, inliers) );
        double sumWE2 = 0.;
        double sumW = 0.;

        for (int i = 0; i < n; ++i) {
            if (inliers[i]) {
                const double e = errors(i);
                // cost(e) / e^2 with cost(e) = 2 b^2 (sqrt(1 + (e/b)^2) - 1), written so that it neither overflows nor
                // loses its digits
                const double w = b > 0. ? 2. / (std::hypot(1., e / b) + 1.) : 1.;
                const double f = FittingError(model, i);
                sumWE2 += w * f * f;
                sumW += w;
            }
        }

        return sumW > 0. ? std::sqrt(sumWE2 / sumW) : 0.;
    }



    // LO-RANSAC
    /* from Chum et al. "ENHANCING RANSAC BY GENERALIZED MODEL OPTIMIZATION" ACCV'04:
       "Different methods of the best model optimization with respect to the two view geometry estimation
       were proposed and tested [1]. The following procedure performed the best.
       Constant number (twenty in our experiments) of samples are drawn only from Ik, while the verification
       is performed on the set of all data points U (so called ‘inner’ RANSAC). Since the proportion of
       inliers in Ik is high, there is no need for the size of sample to be minimal. The problem has shifted
       from minimizing the probability of including an outlier into the sample (the reason for choosing
       minimal sample size) to the problem of reduction of the influence of the noise on model parameters.
       The size of the sample is therefore selected to maximize the probability of drawing an α-sample.
       In a final step, model parameters are ‘polished’ by an iterative reweighted least squares technique."
       [1] O. Chum, J. Matas, and J. Kittler. Locally optimized ransac. In Proc. DAGM. Springer-Verlag, 2003.

       A wide-baseline configuration with a large number of outliers would benefit from implementing the
       above method.

       The following just implements the "simple" (number 2) method from [1], but it seems to be enough for
       a small-baseline stereo configuration.

       TODO: [1] says "Method 3 [Iterative] might be used in real-time procedures when a high number of
       inliers is expected."

       Note on radial distortion:
       Division model, Fitzgibbon CVPR’01: 9 point correspondences define the model
       LO Ransac:
       - Approximated by EG with no radial distortion
       - In LO step, estimate the full model from 9 (or more!) points

    */
    bool OptimizeModel(const Model& model, const InliersVec& inliers, Model* optimizedModel, double *RMS = 0) const
    {
        return MEstimatorIteration(model, inliers, optimizedModel, RMS, 0 /*sigmaMAD_p*/);
    }

    /// full Mestimator
    /// returns the number of successful iterations
    int MEstimator(const Model &model, const InliersVec &inliers, int maxNbIterations, Model* optimizedModel, double *RMS = 0, double *sigmaMAD_p = 0) const
    {
        const size_t n = inliers.size(); // the dataset size
        Vec errors(n);

        for (std::size_t i = 0; i < inliers.size(); ++i) {
            if (inliers[i]) {
                errors(i) = Solver::Error(model, _x1.col(i), _x2.col(i));
            } else {
                errors(i) = 0.;
            }

        }

        double sigmaMAD = SigmaMAD(errors, inliers);
        int i = 0;
        *optimizedModel = model;

        if ( !(sigmaMAD > 0.) ) {
            i = 1; // sigmaMAD is 0: mark the model as optimized, although we didn't compute anything
        }
        // Iterate while the scale of the errors decreases, and keep the model with the smallest scale: the first
        // iteration (from the least-squares model) is always kept, a later one only if it reduces sigma_MAD (#2579: the
        // loop stopped after one iteration, and kept the model of an iteration that increased the scale)
        while (i < maxNbIterations && sigmaMAD > 0.) {
            Model candidate;
            if ( !MEstimatorIterationFromErrors(*optimizedModel, errors, inliers, sigmaMAD, &candidate) ) {
                break;
            }
            Vec candidateErrors(n);
            for (std::size_t j = 0; j < inliers.size(); ++j) {
                candidateErrors(j) = inliers[j] ? Solver::Error(candidate, _x1.col(j), _x2.col(j)) : 0.;
            }
            const double candidateSigmaMAD = SigmaMAD(candidateErrors, inliers);
            if ( (i > 0) && !(candidateSigmaMAD < sigmaMAD) ) {
                break;
            }
            ++i;
            *optimizedModel = candidate;
            errors = candidateErrors;
            sigmaMAD = candidateSigmaMAD;
        }

        if (RMS) {
            *RMS = RobustRMSError(*optimizedModel, inliers);
        }

        if (sigmaMAD_p) {
            *sigmaMAD_p = sigmaMAD;
        }

        return i;
    }


private:


    /// Given matches and a model, compute weights for iterated
    /// least-squares or M-Estimator using the Pseudo-Huber function
    /// Ref.: [HZ] annex A6.8
    static void WeightsPseudoHuberFromErrors(const Mat& x1,
            const Mat& x2,
            const Vec &errors,
            const InliersVec& inliers,
            double sigma,
            Vec *weights,
            Mat* x1Out,
            Mat* x2Out)
    {
        assert(errors.rows() == (int)inliers.size() && weights  && sigma > 0.);

        const double b = InlierThreshold<Solver::CODIMENSION>(sigma); // 95 percentile of the Gaussian

        int nInliers = std::accumulate(inliers.begin(), inliers.end(), 0);
        weights->resize(nInliers, 1);
        x1Out->resize(2, nInliers);
        x2Out->resize(2, nInliers);

        int inlierIndex = 0;

        for (int i = 0; i < errors.rows(); ++i) {
            if (!inliers[i]) {
                continue;
            } else {

                // We use the Pseudo-Huber function
                double d = std::abs(errors(i));
                double d_over_b = d / b;
                double cost = 2 * (b * b) * (std::sqrt(1 + d_over_b * d_over_b) - 1.);

                // the weight of an equation (a row of the DLT systems): its squared error is weighted by cost/d^2
                const double w = (d == 0. || cost <= 0.) ? 1. / sigma : std::sqrt(cost) / (d * sigma);
                // the solvers that weigh the squared errors (weighted means) get the weight of the squared error, so that
                // every solver weighs a squared error by cost/d^2 (#2579: the translation and similarity weighed it by
                // sqrt(cost)/d, and down-weighted the outliers less)
                (*weights)(inlierIndex) = Solver::kWeightsSquaredErrors ? w * w : w;

                x1Out->col(inlierIndex) = x1.col(i);
                x2Out->col(inlierIndex) = x2.col(i);
                ++inlierIndex;
            }
        }
    }


    /// Compute a single iteration of the M-estimor robust optimization algorithm,
    /// M-estimator is implemented as reweighted least-squares. The weights are
    /// computed from a robust cost function. The residuals scale is
    /// evaluated using median absolute deviation (MAD).
    /// The cost function is the Pseudo-Huber cost function, which behaves like d^2
    /// for small d, and abs(d) for large d.
    /// Reference: Hartley & Zisserman sec. A6.8
    bool MEstimatorIterationFromErrors(const Model &model, const Vec& errors, const InliersVec &inliers, double sigmaMAD, Model* optimizedModel) const
    {
        // Iterating over it does iteratively reweighted least squares (IRLS)
        Vec weights;
        Mat x1Inlier, x2Inlier;
        WeightsPseudoHuberFromErrors(_x1, _x2, errors, inliers, sigmaMAD, &weights, &x1Inlier, &x2Inlier);
        assert(weights.rows() == x1Inlier.cols() && x1Inlier.cols() == x2Inlier.cols());
        *optimizedModel = model; //initialize model in case it needs a starting point

        return Solver::ComputeModelFromNSamples(x1Inlier, x2Inlier, weights, optimizedModel) == 1;
    }

    bool MEstimatorIteration(const Model &model, const InliersVec &inliers, Model* optimizedModel, double *RMS = 0, double *sigmaMAD_p = 0) const
    {
        const size_t n = inliers.size(); // the dataset size
        Vec errors(n);

        for (std::size_t i = 0; i < inliers.size(); ++i) {
            if (inliers[i]) {
                errors(i) = Solver::Error(model, _x1.col(i), _x2.col(i));
            } else {
                errors(i) = 0.;
            }

        }

        double sigmaMAD = SigmaMAD(errors, inliers);

        if (sigmaMAD_p) {
            *sigmaMAD_p = sigmaMAD;
        }

        // if sigmaMAD = 0. the model is already optimal
        const bool ok = sigmaMAD > 0. && MEstimatorIterationFromErrors(model, errors, inliers, sigmaMAD, optimizedModel);

        if (!ok) {
            *optimizedModel = model;
        }
        if (RMS) {
            *RMS = RobustRMSError(*optimizedModel, inliers);
        }

        return ok;
    }


private:

    Mat _x1, _x2;       // Normalized input data
    int _w1, _h1, _w2, _h2;
    double _scale; // normalized units per pixel (Solver::NormalizationScale())

    double beta; // beta is the probability that a match is declared inlier by mistake, i.e. the ratio of the "inlier"
    // surface by the total surface. The inlier surface is a disc with radius 1.96s for
    // homography/displacement computation, or a band with width 1.96*s*2 for epipolar geometry (s is the
    // detection noise), and the total surface is the surface of the image.

    // The threshold below which a sample error is considered an inlier
    double inlierThreshold;

public:
    /*
      The following members are public as they may be configured by the user after the constructor.
    */

    double maxOutliersProportion; // Maximum allowed outliers proportion in the input data: used to compute T_N (can be as high as 0.95)
    // In this implementation, PROSAC won't stop before having reached the
    // corresponding inliers rate on the complete data set.

    int iMaxIter; // Maximum number of iterations (number of samples tested), Use -1 to compute it from dMaxOutliersProportion

    int iMaxLOIter; // Maximum number of local optimisations done on the inliers (LO-RANSAC).

    double eta0; // eta0 is the maximum probability that a solution with more than In_star inliers in Un_star exists and was not found
    // after k samples (typically set to 5%, see Sec. 2.2 of [Chum-Matas-05]).


    // probability that at least one of the random samples picked up by RANSAC is free of outliers
    double probability;

private:
    // the number of samples within threshold of model
    int Natron25InliersCount(const Model& model, double threshold) const
    {
        int count = 0;

        for (int i = 0; i < (int)_x1.cols(); ++i) {
            if (Solver::Error( model, _x1.col(i), _x2.col(i) ) < threshold) {
                ++count;
            }
        }

        return count;
    }
};

} // namespace Robust
NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_PROSACKERNELADAPTOR_H
