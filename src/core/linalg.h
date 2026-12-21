// Small dense linear algebra: enough for least squares, Lin-KK and covariances.
#pragma once

#include <vector>

namespace sing {

struct Mat {
    int rows = 0, cols = 0;
    std::vector<double> a;  // row-major

    Mat() = default;
    Mat(int r, int c, double v = 0.0) : rows(r), cols(c), a(static_cast<size_t>(r) * c, v) {}
    double& operator()(int i, int j) { return a[static_cast<size_t>(i) * cols + j]; }
    double operator()(int i, int j) const { return a[static_cast<size_t>(i) * cols + j]; }

    Mat transposed() const;
    Mat operator*(const Mat& o) const;
    std::vector<double> operator*(const std::vector<double>& x) const;
    static Mat identity(int n);
};

struct SVD {
    Mat U;                  // m x n (thin)
    std::vector<double> s;  // n singular values, descending
    Mat V;                  // n x n
};

// Thin SVD of an m x n matrix with m >= n (QR + one-sided Jacobi).
SVD svd(const Mat& A);

// Minimum-norm least squares like numpy.linalg.lstsq: singular values below
// rcond * s_max are dropped; rcond < 0 means eps * max(m, n).
std::vector<double> lstsq(const Mat& A, const std::vector<double>& b, double rcond = -1.0, int* rank = nullptr);

// Moore-Penrose pseudo-inverse (numpy.linalg.pinv, rcond relative).
Mat pinv(const Mat& A, double rcond = 1e-15);

// Solves A x = b (square) with partial pivoting; false if singular.
bool solve(Mat A, std::vector<double> b, std::vector<double>& x);

// Cholesky solve of a symmetric positive definite system; false if not SPD.
bool solveSPD(const Mat& A, const std::vector<double>& b, std::vector<double>& x);

}  // namespace sing
