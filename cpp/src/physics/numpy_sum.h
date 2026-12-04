// numpy_sum.h — numpy.sum of a 1-D array, in numpy's own order: the first item, plus the pairwise sum of the rest
// (blocks of 8 with 8 accumulators, halves above 128 items). Where 1.x orders things by a sum (two surface pieces of a
// symmetric body are as long to the last digit but one), the C++ side must round the same way. No Qt here.
#pragma once

#include <complex>
#include <vector>

namespace flowy::physics {

namespace npsum_detail {
inline double pairwise(const double *a, size_t n) {
    if (n < 8) {
        double res = -0.0;
        for (size_t i = 0; i < n; ++i)
            res += a[i];
        return res;
    }
    if (n <= 128) {
        double r[8];
        for (int j = 0; j < 8; ++j)
            r[j] = a[j];
        size_t i = 8;
        for (; i < n - (n % 8); i += 8)
            for (int j = 0; j < 8; ++j)
                r[j] += a[i + size_t(j)];
        double res = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < n; ++i)
            res += a[i];
        return res;
    }
    size_t n2 = n / 2;
    n2 -= n2 % 8;
    return pairwise(a, n2) + pairwise(a + n2, n - n2);
}
// complex: n = the number of doubles (re, im interleaved)
inline void pairwiseC(const double *a, size_t n, double &rr, double &ri) {
    if (n < 8) {
        rr = -0.0;
        ri = -0.0;
        for (size_t i = 0; i < n; i += 2) {
            rr += a[i];
            ri += a[i + 1];
        }
        return;
    }
    if (n <= 128) {
        double r[8];
        for (int j = 0; j < 8; ++j)
            r[j] = a[j];
        size_t i = 8;
        for (; i < n - (n % 8); i += 8)
            for (int j = 0; j < 8; ++j)
                r[j] += a[i + size_t(j)];
        rr = (r[0] + r[2]) + (r[4] + r[6]);
        ri = (r[1] + r[3]) + (r[5] + r[7]);
        for (; i < n; i += 2) {
            rr += a[i];
            ri += a[i + 1];
        }
        return;
    }
    size_t n2 = n / 2;
    n2 -= n2 % 8;
    double r1, i1, r2, i2;
    pairwiseC(a, n2, r1, i1);
    pairwiseC(a + n2, n - n2, r2, i2);
    rr = r1 + r2;
    ri = i1 + i2;
}
}  // namespace npsum_detail

inline double npSum(const std::vector<double> &a) {
    if (a.empty())
        return 0.0;
    return a[0] + npsum_detail::pairwise(a.data() + 1, a.size() - 1);
}

inline std::complex<double> npSum(const std::vector<std::complex<double>> &a) {
    if (a.empty())
        return {};
    double rr, ri;
    npsum_detail::pairwiseC(reinterpret_cast<const double *>(a.data() + 1), 2 * (a.size() - 1), rr, ri);
    return {a[0].real() + rr, a[0].imag() + ri};
}

// numpy.sum(numpy.abs(numpy.diff(z))): a polyline's length as 1.x computes it
inline double npLength(const std::vector<std::complex<double>> &z) {
    if (z.size() < 2)
        return 0.0;
    std::vector<double> d(z.size() - 1);
    for (size_t k = 0; k + 1 < z.size(); ++k)
        d[k] = std::abs(z[k + 1] - z[k]);
    return npSum(d);
}

}  // namespace flowy::physics
