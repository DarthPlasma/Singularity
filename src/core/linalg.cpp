#include "core/linalg.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace sing {

Mat Mat::transposed() const {
    Mat t(cols, rows);
    for (int i = 0; i < rows; ++i)
        for (int j = 0; j < cols; ++j) t(j, i) = (*this)(i, j);
    return t;
}

Mat Mat::operator*(const Mat& o) const {
    Mat r(rows, o.cols);
    for (int i = 0; i < rows; ++i)
        for (int k = 0; k < cols; ++k) {
            double v = (*this)(i, k);
            if (v == 0.0) continue;
            for (int j = 0; j < o.cols; ++j) r(i, j) += v * o(k, j);
        }
    return r;
}

std::vector<double> Mat::operator*(const std::vector<double>& x) const {
    std::vector<double> y(static_cast<size_t>(rows), 0.0);
    for (int i = 0; i < rows; ++i) {
        double s = 0;
        for (int j = 0; j < cols; ++j) s += (*this)(i, j) * x[static_cast<size_t>(j)];
        y[static_cast<size_t>(i)] = s;
    }
    return y;
}

Mat Mat::identity(int n) {
    Mat I(n, n);
    for (int i = 0; i < n; ++i) I(i, i) = 1.0;
    return I;
}

namespace {

// Householder QR in place: A (m x n, m >= n) becomes R in its upper part;
// the reflectors are applied to the extra matrix B (m x k) as Q^T B.
void householderQR(Mat& A, Mat* B) {
    int m = A.rows, n = A.cols;
    std::vector<double> v(static_cast<size_t>(m));
    for (int k = 0; k < n && k < m; ++k) {
        double norm = 0;
        for (int i = k; i < m; ++i) norm += A(i, k) * A(i, k);
        norm = std::sqrt(norm);
        if (norm == 0.0) continue;
        double alpha = A(k, k) > 0 ? -norm : norm;
        for (int i = 0; i < m; ++i) v[static_cast<size_t>(i)] = 0;
        v[static_cast<size_t>(k)] = A(k, k) - alpha;
        for (int i = k + 1; i < m; ++i) v[static_cast<size_t>(i)] = A(i, k);
        double vv = 0;
        for (int i = k; i < m; ++i) vv += v[static_cast<size_t>(i)] * v[static_cast<size_t>(i)];
        if (vv == 0.0) continue;
        auto apply = [&](Mat& M, int c0) {
            for (int j = c0; j < M.cols; ++j) {
                double s = 0;
                for (int i = k; i < m; ++i) s += v[static_cast<size_t>(i)] * M(i, j);
                s = 2.0 * s / vv;
                if (s == 0.0) continue;
                for (int i = k; i < m; ++i) M(i, j) -= s * v[static_cast<size_t>(i)];
            }
        };
        apply(A, k);
        if (B) apply(*B, 0);
        for (int i = k + 1; i < m; ++i) A(i, k) = 0.0;
    }
}

// One-sided Jacobi on W (n x n): W = U S V^T.
void jacobi(Mat& W, Mat& V, std::vector<double>& s) {
    int m = W.rows, n = W.cols;
    V = Mat::identity(n);
    const double eps = std::numeric_limits<double>::epsilon();
    for (int sweep = 0; sweep < 60; ++sweep) {
        bool rotated = false;
        for (int p = 0; p < n - 1; ++p)
            for (int q = p + 1; q < n; ++q) {
                double alpha = 0, beta = 0, gamma = 0;
                for (int i = 0; i < m; ++i) {
                    double wp = W(i, p), wq = W(i, q);
                    alpha += wp * wp;
                    beta += wq * wq;
                    gamma += wp * wq;
                }
                if (gamma == 0.0 || std::fabs(gamma) <= eps * std::sqrt(alpha * beta)) continue;
                rotated = true;
                double zeta = (beta - alpha) / (2.0 * gamma);
                double t = (zeta >= 0 ? 1.0 : -1.0) / (std::fabs(zeta) + std::sqrt(1.0 + zeta * zeta));
                double c = 1.0 / std::sqrt(1.0 + t * t), sn = c * t;
                for (int i = 0; i < m; ++i) {
                    double wp = W(i, p), wq = W(i, q);
                    W(i, p) = c * wp - sn * wq;
                    W(i, q) = sn * wp + c * wq;
                }
                for (int i = 0; i < n; ++i) {
                    double vp = V(i, p), vq = V(i, q);
                    V(i, p) = c * vp - sn * vq;
                    V(i, q) = sn * vp + c * vq;
                }
            }
        if (!rotated) break;
    }
    s.assign(static_cast<size_t>(n), 0.0);
    for (int j = 0; j < n; ++j) {
        double nrm = 0;
        for (int i = 0; i < m; ++i) nrm += W(i, j) * W(i, j);
        s[static_cast<size_t>(j)] = std::sqrt(nrm);
    }
}

}  // namespace

SVD svd(const Mat& A) {
    int m = A.rows, n = A.cols;
    SVD out;
    Mat R = A;
    Mat Q;  // Q^T accumulated as identity transformed
    bool reduce = m > n;
    Mat QtI;
    if (reduce) {
        QtI = Mat::identity(m);
        householderQR(R, &QtI);  // QtI = Q^T
        Mat Rs(n, n);
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) Rs(i, j) = R(i, j);
        R = Rs;
    }
    Mat V;
    std::vector<double> s;
    jacobi(R, V, s);
    // sort descending
    std::vector<int> idx(static_cast<size_t>(n));
    std::iota(idx.begin(), idx.end(), 0);
    std::sort(idx.begin(), idx.end(), [&](int x, int y) { return s[static_cast<size_t>(x)] > s[static_cast<size_t>(y)]; });
    Mat Ur(R.rows, n), Vs(n, n);
    out.s.resize(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k) {
        int j = idx[static_cast<size_t>(k)];
        double sv = s[static_cast<size_t>(j)];
        out.s[static_cast<size_t>(k)] = sv;
        for (int i = 0; i < R.rows; ++i) Ur(i, k) = sv > 0 ? R(i, j) / sv : 0.0;
        for (int i = 0; i < n; ++i) Vs(i, k) = V(i, j);
    }
    out.V = Vs;
    if (reduce) {
        // U = Q * [Ur; 0]  with Q = QtI^T
        out.U = Mat(m, n);
        for (int i = 0; i < m; ++i)
            for (int k = 0; k < n; ++k) {
                double acc = 0;
                for (int l = 0; l < n; ++l) acc += QtI(l, i) * Ur(l, k);
                out.U(i, k) = acc;
            }
    } else {
        out.U = Ur;
    }
    return out;
}

std::vector<double> lstsq(const Mat& A, const std::vector<double>& b, double rcond, int* rank) {
    int m = A.rows, n = A.cols;
    if (m < n) {
        // underdetermined: minimum norm through the transposed SVD
        SVD d = svd(A.transposed());  // A^T = U S V^T -> A = V S U^T
        double smax = d.s.empty() ? 0 : d.s[0];
        double cut = (rcond < 0 ? std::numeric_limits<double>::epsilon() * std::max(m, n) : rcond) * smax;
        std::vector<double> x(static_cast<size_t>(n), 0.0);
        int r = 0;
        for (int k = 0; k < m; ++k) {
            double sk = d.s[static_cast<size_t>(k)];
            if (sk <= cut) continue;
            ++r;
            double c = 0;
            for (int i = 0; i < m; ++i) c += d.V(i, k) * b[static_cast<size_t>(i)];
            c /= sk;
            for (int j = 0; j < n; ++j) x[static_cast<size_t>(j)] += c * d.U(j, k);
        }
        if (rank) *rank = r;
        return x;
    }
    // QR first, then SVD of R (n x n)
    Mat R = A;
    Mat B(m, 1);
    for (int i = 0; i < m; ++i) B(i, 0) = b[static_cast<size_t>(i)];
    householderQR(R, &B);
    Mat Rs(n, n);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) Rs(i, j) = R(i, j);
    SVD d = svd(Rs);
    double smax = d.s.empty() ? 0 : d.s[0];
    double cut = (rcond < 0 ? std::numeric_limits<double>::epsilon() * std::max(m, n) : rcond) * smax;
    std::vector<double> x(static_cast<size_t>(n), 0.0);
    int r = 0;
    for (int k = 0; k < n; ++k) {
        double sk = d.s[static_cast<size_t>(k)];
        if (sk <= cut) continue;
        ++r;
        double c = 0;
        for (int i = 0; i < n; ++i) c += d.U(i, k) * B(i, 0);
        c /= sk;
        for (int j = 0; j < n; ++j) x[static_cast<size_t>(j)] += c * d.V(j, k);
    }
    if (rank) *rank = r;
    return x;
}

Mat pinv(const Mat& A, double rcond) {
    int m = A.rows, n = A.cols;
    bool tr = m < n;
    Mat M = tr ? A.transposed() : A;
    SVD d = svd(M);
    double cut = rcond * (d.s.empty() ? 0 : d.s[0]);
    int mm = M.rows, nn = M.cols;
    Mat P(nn, mm);  // pinv(M) = V S^+ U^T
    for (int k = 0; k < nn; ++k) {
        double sk = d.s[static_cast<size_t>(k)];
        if (sk <= cut) continue;
        for (int i = 0; i < nn; ++i) {
            double v = d.V(i, k) / sk;
            if (v == 0.0) continue;
            for (int j = 0; j < mm; ++j) P(i, j) += v * d.U(j, k);
        }
    }
    return tr ? P.transposed() : P;
}

bool solve(Mat A, std::vector<double> b, std::vector<double>& x) {
    int n = A.rows;
    for (int k = 0; k < n; ++k) {
        int piv = k;
        for (int i = k + 1; i < n; ++i)
            if (std::fabs(A(i, k)) > std::fabs(A(piv, k))) piv = i;
        if (A(piv, k) == 0.0) return false;
        if (piv != k) {
            for (int j = 0; j < n; ++j) std::swap(A(k, j), A(piv, j));
            std::swap(b[static_cast<size_t>(k)], b[static_cast<size_t>(piv)]);
        }
        for (int i = k + 1; i < n; ++i) {
            double f = A(i, k) / A(k, k);
            if (f == 0.0) continue;
            for (int j = k; j < n; ++j) A(i, j) -= f * A(k, j);
            b[static_cast<size_t>(i)] -= f * b[static_cast<size_t>(k)];
        }
    }
    x.assign(static_cast<size_t>(n), 0.0);
    for (int i = n - 1; i >= 0; --i) {
        double s = b[static_cast<size_t>(i)];
        for (int j = i + 1; j < n; ++j) s -= A(i, j) * x[static_cast<size_t>(j)];
        x[static_cast<size_t>(i)] = s / A(i, i);
    }
    return true;
}

bool solveSPD(const Mat& A, const std::vector<double>& b, std::vector<double>& x) {
    int n = A.rows;
    Mat L(n, n);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j <= i; ++j) {
            double s = A(i, j);
            for (int k = 0; k < j; ++k) s -= L(i, k) * L(j, k);
            if (i == j) {
                if (s <= 0.0 || !std::isfinite(s)) return false;
                L(i, i) = std::sqrt(s);
            } else {
                L(i, j) = s / L(j, j);
            }
        }
    std::vector<double> y(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        double s = b[static_cast<size_t>(i)];
        for (int k = 0; k < i; ++k) s -= L(i, k) * y[static_cast<size_t>(k)];
        y[static_cast<size_t>(i)] = s / L(i, i);
    }
    x.assign(static_cast<size_t>(n), 0.0);
    for (int i = n - 1; i >= 0; --i) {
        double s = y[static_cast<size_t>(i)];
        for (int k = i + 1; k < n; ++k) s -= L(k, i) * x[static_cast<size_t>(k)];
        x[static_cast<size_t>(i)] = s / L(i, i);
    }
    return true;
}

}  // namespace sing
