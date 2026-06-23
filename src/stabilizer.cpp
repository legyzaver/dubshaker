// Dubshaker - Video stabilization core
// Motion estimation via OpenCV optical flow + RANSAC
// Path smoothing ported from Deshaker (GPLv2, Gunnar Thalin)

#include "stabilizer.h"

#include <cstdio>
#include <cmath>
#include <cstring>
#include <fstream>
#include <algorithm>
#include <numeric>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/video/tracking.hpp>
#include <opencv2/calib3d.hpp>

// ============================================================================
// Pass 1: Motion estimation
// Uses OpenCV goodFeaturesToTrack + Lucas-Kanade optical flow + estimateAffine2D
// (RANSAC-based, replaces Deshaker's manual block matching + CalcGlobalMotion2)
// ============================================================================

GlobalMotion estimate_motion(const uint8_t* prev_gray, const uint8_t* curr_gray,
                             int width, int height, int block_size) {
    (void)block_size;
    GlobalMotion gm = {0, 0, 0, 1.0};

    cv::Mat prev(height, width, CV_8UC1, const_cast<uint8_t*>(prev_gray));
    cv::Mat curr(height, width, CV_8UC1, const_cast<uint8_t*>(curr_gray));

    std::vector<cv::Point2f> prev_pts;
    cv::goodFeaturesToTrack(prev, prev_pts, 300, 0.01, 15);

    if (prev_pts.size() < 10)
        return gm;

    std::vector<cv::Point2f> curr_pts;
    std::vector<uchar> status;
    std::vector<float> err;
    cv::calcOpticalFlowPyrLK(prev, curr, prev_pts, curr_pts, status, err);

    std::vector<cv::Point2f> good_prev, good_curr;
    for (size_t i = 0; i < status.size(); i++) {
        if (status[i]) {
            good_prev.push_back(prev_pts[i]);
            good_curr.push_back(curr_pts[i]);
        }
    }

    if (good_prev.size() < 6)
        return gm;

    // RANSAC affine estimation (same goal as Deshaker's CalcGlobalMotion2)
    cv::Mat inliers;
    cv::Mat T = cv::estimateAffine2D(good_prev, good_curr, inliers,
                                      cv::RANSAC, 3.0, 2000, 0.99);

    if (T.empty())
        return gm;

    // Extract translation, rotation, scale from affine matrix
    // T = [a  -b  tx]
    //     [b   a  ty]
    double a = T.at<double>(0, 0);
    double b = T.at<double>(1, 0);
    gm.dx = T.at<double>(0, 2);
    gm.dy = T.at<double>(1, 2);
    gm.rotation = atan2(b, a) * 180.0 / CV_PI;
    gm.zoom = sqrt(a * a + b * b);

    return gm;
}

// ============================================================================
// Pass 2: Path smoothing
// Ported from Deshaker's GaussSeidelSolvePath / GaussSeidelSolvePath2
// Minimizes: smoothness_weight * (correction)^2 + (curvature)^2
// ============================================================================

static bool gauss_seidel_solve(int n, const double* path, double* x,
                                const double* smoothness, double error_tol) {
    int last = n - 1;
    for (int iter = 0; iter < 100000; iter++) {
        double diff = 0.0;
        x[0] = path[0];
        for (int i = 1; i < last; i++) {
            double xi = (smoothness[i] * path[i] + x[i - 1] + x[i + 1]) /
                        (2.0 + smoothness[i]);
            diff += fabs(xi - x[i]);
            x[i] = xi;
        }
        x[last] = path[last];
        if (diff < error_tol)
            return true;
    }
    return true;
}

static void smooth_component(const std::vector<double>& raw_path,
                              std::vector<double>& smoothed,
                              double smoothness_weight, double max_diff) {
    int n = (int)raw_path.size();
    if (n < 3) {
        smoothed = raw_path;
        return;
    }

    // Build cumulative path
    std::vector<double> cum(n);
    cum[0] = raw_path[0];
    for (int i = 1; i < n; i++)
        cum[i] = cum[i - 1] + raw_path[i];

    std::vector<double> smooth_cum(n, 0.0);
    std::vector<double> per_frame_smoothness(n, smoothness_weight);

    // Iteratively solve, increasing weight where correction exceeds max_diff
    // (direct port of GaussSeidelSolvePath logic)
    for (int outer = 0; outer < 50; outer++) {
        gauss_seidel_solve(n, cum.data(), smooth_cum.data(),
                           per_frame_smoothness.data(), 0.001);

        bool needs_retry = false;
        for (int i = 1; i < n - 1; i++) {
            if (fabs(cum[i] - smooth_cum[i]) > max_diff) {
                per_frame_smoothness[i] *= 1.05;
                needs_retry = true;
            }
        }
        if (!needs_retry)
            break;
    }

    // Convert back to per-frame deltas
    smoothed.resize(n);
    smoothed[0] = smooth_cum[0];
    for (int i = 1; i < n; i++)
        smoothed[i] = smooth_cum[i] - smooth_cum[i - 1];
}

std::vector<GlobalMotion> smooth_path(const std::vector<GlobalMotion>& raw_motions,
                                       int smoothness) {
    int n = (int)raw_motions.size();
    if (n < 3) return raw_motions;

    // Map user smoothness (1-100) to Deshaker's internal weight
    // Deshaker uses: lower weight = smoother. User expects higher = smoother.
    // Typical Deshaker range: 1000 (very smooth) to 1 (no smoothing)
    double weight = std::max(0.01, 1000.0 / std::max(1, smoothness));
    double max_shift = 50.0;
    double max_rotation = 5.0;

    std::vector<double> dx(n), dy(n), rot(n);
    for (int i = 0; i < n; i++) {
        dx[i] = raw_motions[i].dx;
        dy[i] = raw_motions[i].dy;
        rot[i] = raw_motions[i].rotation;
    }

    std::vector<double> sdx, sdy, srot;
    smooth_component(dx, sdx, weight, max_shift);
    smooth_component(dy, sdy, weight, max_shift);
    smooth_component(rot, srot, weight, max_rotation);

    std::vector<GlobalMotion> result(n);
    for (int i = 0; i < n; i++) {
        result[i].dx = sdx[i];
        result[i].dy = sdy[i];
        result[i].rotation = srot[i];
        result[i].zoom = raw_motions[i].zoom;
    }
    return result;
}

GlobalMotion compute_correction(const GlobalMotion& cumulative_raw,
                                const GlobalMotion& cumulative_smooth) {
    return {
        cumulative_smooth.dx - cumulative_raw.dx,
        cumulative_smooth.dy - cumulative_raw.dy,
        cumulative_smooth.rotation - cumulative_raw.rotation,
        cumulative_smooth.zoom / std::max(0.001, cumulative_raw.zoom)
    };
}

// ============================================================================
// Motion log I/O (Deshaker-compatible format)
// ============================================================================

bool FrameMotionLog::save(const std::string& path) const {
    std::ofstream f(path);
    if (!f) return false;
    f << "# Dubshaker motion log v1\n";
    f << "# width=" << width << " height=" << height << " fps=" << fps << "\n";
    f << "# frame dx dy rotation zoom\n";
    for (size_t i = 0; i < motions.size(); i++) {
        auto& m = motions[i];
        f << i << " " << m.dx << " " << m.dy << " "
          << m.rotation << " " << m.zoom << "\n";
    }
    return f.good();
}

bool FrameMotionLog::load(const std::string& path) {
    std::ifstream f(path);
    if (!f) return false;
    motions.clear();
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') {
            if (line.find("width=") != std::string::npos) {
                sscanf(line.c_str(), "# width=%d height=%d fps=%lf",
                       &width, &height, &fps);
            }
            continue;
        }
        int idx;
        GlobalMotion gm;
        if (sscanf(line.c_str(), "%d %lf %lf %lf %lf",
                   &idx, &gm.dx, &gm.dy, &gm.rotation, &gm.zoom) == 5) {
            motions.push_back(gm);
        }
    }
    return !motions.empty();
}
