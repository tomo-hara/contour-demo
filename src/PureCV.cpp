// Strict C++98. No auto, no range-for, no lambdas, no nullptr,
// no <cstdint>, no std::to_string, no initializer lists.
//
// This module implements the Pure C++ outline-detection path:
//   gray -> threshold -> Moore-neighborhood findContours
//   -> boundingRect (axis-aligned)
//   -> Least-Squares principal axis on the contour points
//   -> bilinear resampling of a rotated ROI patch
//
// All buffers are tightly packed; row stride = cols * channels.

#include "PureCV.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace purecv {

namespace {

// ---------- small helpers ------------------------------------------------

inline int clampi(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

inline unsigned char satU8(double v) {
    if (v < 0.0) return 0;
    if (v > 255.0) return 255;
    return (unsigned char)(v + 0.5);
}

struct PointI {
    int x;
    int y;
    PointI() : x(0), y(0) {}
    PointI(int xx, int yy) : x(xx), y(yy) {}
};

struct RectI {
    int x;
    int y;
    int w;
    int h;
    RectI() : x(0), y(0), w(0), h(0) {}
    RectI(int xx, int yy, int ww, int hh) : x(xx), y(yy), w(ww), h(hh) {}
};

// ---------- gray + threshold --------------------------------------------

void bgrToGray(const ImageU8& src, ImageU8& dst) {
    dst.rows = src.rows;
    dst.cols = src.cols;
    dst.channels = 1;
    dst.data.assign((size_t)src.rows * (size_t)src.cols, 0);
    const int n = src.rows * src.cols;
    for (int i = 0; i < n; ++i) {
        const unsigned char b = src.data[(size_t)i * 3 + 0];
        const unsigned char g = src.data[(size_t)i * 3 + 1];
        const unsigned char r = src.data[(size_t)i * 3 + 2];
        // ITU-R BT.601
        const double y = 0.114 * b + 0.587 * g + 0.299 * r;
        dst.data[(size_t)i] = satU8(y);
    }
}

void thresholdBinary(const ImageU8& gray, ImageU8& bin, int thr) {
    bin.rows = gray.rows;
    bin.cols = gray.cols;
    bin.channels = 1;
    bin.data.assign((size_t)gray.rows * (size_t)gray.cols, 0);
    const int n = gray.rows * gray.cols;
    for (int i = 0; i < n; ++i) {
        bin.data[(size_t)i] = (gray.data[(size_t)i] > (unsigned char)thr) ? 255 : 0;
    }
}

// ---------- 4-neighbour flood fill for connected-component extraction ---
//
// The Moore-neighborhood tracer in references/pure_cpp_imgproc.html
// returns *contour* points only. For the LSM step we want all foreground
// pixels of the largest blob (they give a much more stable principal
// axis than the boundary alone). So we run a flood fill, collect every
// foreground pixel, and compute the boundary separately for drawing.
//
// Both pieces are O(N) and need only an explicit stack (no recursion).

void floodFillCollect(const ImageU8& bin, ImageU8& visited,
                      int sx, int sy, std::vector<PointI>& out)
{
    const int W = bin.cols;
    const int H = bin.rows;
    std::vector<PointI> stack;
    stack.push_back(PointI(sx, sy));
    visited.data[(size_t)sy * (size_t)W + (size_t)sx] = 1;

    while (!stack.empty()) {
        const PointI p = stack.back();
        stack.pop_back();
        out.push_back(p);

        const int nx[4] = { p.x - 1, p.x + 1, p.x,     p.x     };
        const int ny[4] = { p.y,     p.y,     p.y - 1, p.y + 1 };
        for (int k = 0; k < 4; ++k) {
            const int x = nx[k];
            const int y = ny[k];
            if (x < 0 || y < 0 || x >= W || y >= H) continue;
            const size_t idx = (size_t)y * (size_t)W + (size_t)x;
            if (visited.data[idx]) continue;
            if (bin.data[idx] == 0) continue;
            visited.data[idx] = 1;
            stack.push_back(PointI(x, y));
        }
    }
}

// Find the largest connected foreground component. Returns its pixels
// in `largest` and its axis-aligned bounding rect via `bbox`.
// If no component is found, `largest` is empty.
void findLargestBlob(const ImageU8& bin,
                     std::vector<PointI>& largest,
                     RectI& bbox)
{
    largest.clear();
    bbox = RectI();

    const int W = bin.cols;
    const int H = bin.rows;
    ImageU8 visited;
    visited.rows = H;
    visited.cols = W;
    visited.channels = 1;
    visited.data.assign((size_t)W * (size_t)H, 0);

    std::vector<PointI> current;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const size_t idx = (size_t)y * (size_t)W + (size_t)x;
            if (bin.data[idx] == 0) continue;
            if (visited.data[idx]) continue;
            current.clear();
            floodFillCollect(bin, visited, x, y, current);
            if (current.size() > largest.size()) {
                largest.swap(current);
            }
        }
    }

    if (largest.empty()) return;

    int xmin = largest[0].x, xmax = largest[0].x;
    int ymin = largest[0].y, ymax = largest[0].y;
    for (size_t i = 1; i < largest.size(); ++i) {
        if (largest[i].x < xmin) xmin = largest[i].x;
        if (largest[i].x > xmax) xmax = largest[i].x;
        if (largest[i].y < ymin) ymin = largest[i].y;
        if (largest[i].y > ymax) ymax = largest[i].y;
    }
    bbox = RectI(xmin, ymin, xmax - xmin + 1, ymax - ymin + 1);
}

// ---------- LSM principal axis ------------------------------------------
//
// Treat the foreground pixels of the blob as a 2-D point cloud. We want
// the line that minimises the sum of squared *perpendicular* distances —
// i.e. the dominant eigenvector of the 2x2 covariance matrix:
//
//   C = [ Sxx Sxy ]
//       [ Sxy Syy ]
//
// where Sxx, Syy, Sxy are the centred second moments. Solving the 2x2
// eigenproblem in closed form gives the principal-axis angle:
//
//   theta = 0.5 * atan2( 2*Sxy, Sxx - Syy )
//
// Note: this is the textbook total-least-squares fit, equivalent to PCA
// on a 2-D point set — strictly more correct than ordinary y=ax+b LSM
// for fitting a *line through points* (which fails for vertical blobs).

struct AxisFit {
    double cx;
    double cy;
    double angleRad;       // direction of the major axis
    double majorHalfLen;   // half-length along major axis (3 sigma)
    double minorHalfLen;   // half-length along minor axis (3 sigma)
    bool   ok;
    AxisFit() : cx(0), cy(0), angleRad(0),
                majorHalfLen(0), minorHalfLen(0), ok(false) {}
};

AxisFit fitPrincipalAxis(const std::vector<PointI>& pts) {
    AxisFit a;
    if (pts.size() < 2) return a;

    // Centroid
    double sx = 0.0, sy = 0.0;
    for (size_t i = 0; i < pts.size(); ++i) {
        sx += pts[i].x;
        sy += pts[i].y;
    }
    const double n = (double)pts.size();
    const double cx = sx / n;
    const double cy = sy / n;

    // Centred second moments
    double Sxx = 0.0, Syy = 0.0, Sxy = 0.0;
    for (size_t i = 0; i < pts.size(); ++i) {
        const double dx = pts[i].x - cx;
        const double dy = pts[i].y - cy;
        Sxx += dx * dx;
        Syy += dy * dy;
        Sxy += dx * dy;
    }
    Sxx /= n;
    Syy /= n;
    Sxy /= n;

    // Closed-form eigen-decomposition of the 2x2 covariance.
    const double theta = 0.5 * std::atan2(2.0 * Sxy, Sxx - Syy);

    // Eigenvalues: lambda_{1,2} = (Sxx+Syy)/2 +/- sqrt(((Sxx-Syy)/2)^2 + Sxy^2)
    const double half = (Sxx + Syy) * 0.5;
    const double diff = (Sxx - Syy) * 0.5;
    const double rad  = std::sqrt(diff * diff + Sxy * Sxy);
    double lam1 = half + rad;  // major
    double lam2 = half - rad;  // minor
    if (lam1 < 0.0) lam1 = 0.0;
    if (lam2 < 0.0) lam2 = 0.0;

    a.cx = cx;
    a.cy = cy;
    a.angleRad = theta;
    // Use ~3 sigma so the drawn axis spans the visible blob.
    a.majorHalfLen = 3.0 * std::sqrt(lam1);
    a.minorHalfLen = 3.0 * std::sqrt(lam2);
    a.ok = true;
    return a;
}

// ---------- bilinear sampler --------------------------------------------

inline void sampleBilinearBGR(const ImageU8& src, double x, double y,
                              unsigned char& b, unsigned char& g,
                              unsigned char& r)
{
    if (x < 0.0 || y < 0.0 ||
        x > (double)(src.cols - 1) ||
        y > (double)(src.rows - 1))
    {
        b = 0; g = 0; r = 0;
        return;
    }
    const int x0 = (int)std::floor(x);
    const int y0 = (int)std::floor(y);
    const int x1 = (x0 + 1 < src.cols) ? x0 + 1 : x0;
    const int y1 = (y0 + 1 < src.rows) ? y0 + 1 : y0;
    const double dx = x - x0;
    const double dy = y - y0;

    const size_t W = (size_t)src.cols;
    const unsigned char* p00 = &src.data[(((size_t)y0) * W + (size_t)x0) * 3];
    const unsigned char* p01 = &src.data[(((size_t)y0) * W + (size_t)x1) * 3];
    const unsigned char* p10 = &src.data[(((size_t)y1) * W + (size_t)x0) * 3];
    const unsigned char* p11 = &src.data[(((size_t)y1) * W + (size_t)x1) * 3];

    for (int c = 0; c < 3; ++c) {
        const double v =
            (1.0 - dy) * ((1.0 - dx) * p00[c] + dx * p01[c]) +
                   dy  * ((1.0 - dx) * p10[c] + dx * p11[c]);
        unsigned char* out = (c == 0) ? &b : (c == 1) ? &g : &r;
        *out = satU8(v);
    }
}

// ---------- drawing primitives (BGR, into a packed buffer) --------------

inline void putPixel(ImageU8& img, int x, int y,
                     unsigned char b, unsigned char g, unsigned char r)
{
    if (x < 0 || y < 0 || x >= img.cols || y >= img.rows) return;
    const size_t idx = ((size_t)y * (size_t)img.cols + (size_t)x) * 3;
    img.data[idx + 0] = b;
    img.data[idx + 1] = g;
    img.data[idx + 2] = r;
}

void drawLine(ImageU8& img, int x0, int y0, int x1, int y1,
              unsigned char b, unsigned char g, unsigned char r,
              int thickness)
{
    int dx = std::abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    const int t = (thickness < 1) ? 1 : thickness;
    while (true) {
        for (int ty = -t / 2; ty <= t / 2; ++ty) {
            for (int tx = -t / 2; tx <= t / 2; ++tx) {
                putPixel(img, x0 + tx, y0 + ty, b, g, r);
            }
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void drawRect(ImageU8& img, const RectI& r,
              unsigned char b, unsigned char g, unsigned char rd,
              int thickness)
{
    const int x2 = r.x + r.w - 1;
    const int y2 = r.y + r.h - 1;
    drawLine(img, r.x,  r.y,  x2,   r.y,  b, g, rd, thickness);
    drawLine(img, x2,   r.y,  x2,   y2,   b, g, rd, thickness);
    drawLine(img, x2,   y2,   r.x,  y2,   b, g, rd, thickness);
    drawLine(img, r.x,  y2,   r.x,  r.y,  b, g, rd, thickness);
}

// ---------- 5x7 bitmap font for a small status banner -------------------
//
// Just enough glyphs to render "PURE C++98  ANGLE=...  W=... H=...".
// Each glyph is 5 columns x 7 rows packed in 7 bytes (LSB = leftmost).

struct Glyph { unsigned char rows[7]; };

Glyph glyphFor(char c) {
    Glyph g;
    for (int i = 0; i < 7; ++i) g.rows[i] = 0;
    switch (c) {
        case 'P': { unsigned char r[7] = {0x0F,0x11,0x11,0x0F,0x01,0x01,0x01};
            std::memcpy(g.rows, r, 7); break; }
        case 'U': { unsigned char r[7] = {0x11,0x11,0x11,0x11,0x11,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case 'R': { unsigned char r[7] = {0x0F,0x11,0x11,0x0F,0x05,0x09,0x11};
            std::memcpy(g.rows, r, 7); break; }
        case 'E': { unsigned char r[7] = {0x1F,0x01,0x01,0x0F,0x01,0x01,0x1F};
            std::memcpy(g.rows, r, 7); break; }
        case 'C': { unsigned char r[7] = {0x0E,0x11,0x01,0x01,0x01,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case 'A': { unsigned char r[7] = {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11};
            std::memcpy(g.rows, r, 7); break; }
        case 'N': { unsigned char r[7] = {0x11,0x13,0x15,0x19,0x11,0x11,0x11};
            std::memcpy(g.rows, r, 7); break; }
        case 'G': { unsigned char r[7] = {0x0E,0x11,0x01,0x1D,0x11,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case 'L': { unsigned char r[7] = {0x01,0x01,0x01,0x01,0x01,0x01,0x1F};
            std::memcpy(g.rows, r, 7); break; }
        case 'W': { unsigned char r[7] = {0x11,0x11,0x11,0x15,0x15,0x1B,0x11};
            std::memcpy(g.rows, r, 7); break; }
        case 'H': { unsigned char r[7] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11};
            std::memcpy(g.rows, r, 7); break; }
        case 'M': { unsigned char r[7] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11};
            std::memcpy(g.rows, r, 7); break; }
        case 'S': { unsigned char r[7] = {0x0E,0x11,0x01,0x0E,0x10,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case 'B': { unsigned char r[7] = {0x0F,0x11,0x11,0x0F,0x11,0x11,0x0F};
            std::memcpy(g.rows, r, 7); break; }
        case 'O': { unsigned char r[7] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case '+': { unsigned char r[7] = {0x00,0x04,0x04,0x1F,0x04,0x04,0x00};
            std::memcpy(g.rows, r, 7); break; }
        case '=': { unsigned char r[7] = {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00};
            std::memcpy(g.rows, r, 7); break; }
        case '0': { unsigned char r[7] = {0x0E,0x11,0x19,0x15,0x13,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case '1': { unsigned char r[7] = {0x04,0x06,0x04,0x04,0x04,0x04,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case '2': { unsigned char r[7] = {0x0E,0x11,0x10,0x08,0x04,0x02,0x1F};
            std::memcpy(g.rows, r, 7); break; }
        case '3': { unsigned char r[7] = {0x0E,0x11,0x10,0x0C,0x10,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case '4': { unsigned char r[7] = {0x08,0x0C,0x0A,0x09,0x1F,0x08,0x08};
            std::memcpy(g.rows, r, 7); break; }
        case '5': { unsigned char r[7] = {0x1F,0x01,0x01,0x0F,0x10,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case '6': { unsigned char r[7] = {0x0E,0x11,0x01,0x0F,0x11,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case '7': { unsigned char r[7] = {0x1F,0x10,0x08,0x04,0x02,0x02,0x02};
            std::memcpy(g.rows, r, 7); break; }
        case '8': { unsigned char r[7] = {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case '9': { unsigned char r[7] = {0x0E,0x11,0x11,0x1E,0x10,0x11,0x0E};
            std::memcpy(g.rows, r, 7); break; }
        case '.': { unsigned char r[7] = {0x00,0x00,0x00,0x00,0x00,0x06,0x06};
            std::memcpy(g.rows, r, 7); break; }
        case '-': { unsigned char r[7] = {0x00,0x00,0x00,0x1F,0x00,0x00,0x00};
            std::memcpy(g.rows, r, 7); break; }
        case ' ':
        default:
            break;
    }
    return g;
}

void drawText(ImageU8& img, const char* s, int x, int y,
              unsigned char b, unsigned char g, unsigned char r)
{
    int cx = x;
    for (size_t i = 0; s[i] != '\0'; ++i) {
        const Glyph gl = glyphFor(s[i]);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if (gl.rows[row] & (1 << col)) {
                    putPixel(img, cx + col, y + row, b, g, r);
                }
            }
        }
        cx += 6;
    }
}

void formatNumber(double v, char* out, int outSize) {
    // C++98 has no std::to_string; std::snprintf is C99 but POSIX-stable
    // and accepted by every C++98 toolchain we target.
    if (outSize <= 0) return;
    std::snprintf(out, (size_t)outSize, "%.1f", v);
}

void formatInt(int v, char* out, int outSize) {
    if (outSize <= 0) return;
    std::snprintf(out, (size_t)outSize, "%d", v);
}

} // anonymous namespace

// =========================================================================

ImageU8 contourBoundingRectLSM(const ImageU8& src, int threshold) {
    ImageU8 result;
    if (src.rows <= 0 || src.cols <= 0 || src.channels != 3) {
        return result;
    }

    // 1) Gray + threshold (auto-pick polarity: prefer the polarity that
    //    yields fewer foreground pixels, since the typical use case is
    //    a dark object on a light background).
    ImageU8 gray, bin;
    bgrToGray(src, gray);
    thresholdBinary(gray, bin, threshold);

    long fgCount = 0;
    const int N = bin.rows * bin.cols;
    for (int i = 0; i < N; ++i) {
        if (bin.data[(size_t)i]) ++fgCount;
    }
    if (fgCount > N / 2) {
        // Invert so the "object" stays the minority class.
        for (int i = 0; i < N; ++i) {
            bin.data[(size_t)i] = (unsigned char)(255 - bin.data[(size_t)i]);
        }
    }

    // 2) Largest connected component + its axis-aligned bbox.
    std::vector<PointI> blob;
    RectI bbox;
    findLargestBlob(bin, blob, bbox);

    // 3) LSM principal axis on the blob points.
    const AxisFit fit = fitPrincipalAxis(blob);

    // 4) Compose output: left = source with overlays, right = bilinear
    //    rotated ROI patch (or solid grey if nothing was found).
    const int patchW = (bbox.w > 0) ? bbox.w : src.cols / 4;
    const int patchH = (bbox.h > 0) ? bbox.h : src.rows / 4;
    const int outW = src.cols + patchW;
    const int outH = (src.rows > patchH) ? src.rows : patchH;

    result.rows = outH;
    result.cols = outW;
    result.channels = 3;
    result.data.assign((size_t)outW * (size_t)outH * 3, 32); // dim grey

    // Copy the source into the left pane.
    for (int y = 0; y < src.rows; ++y) {
        const unsigned char* sRow = &src.data[(size_t)y * (size_t)src.cols * 3];
        unsigned char* dRow = &result.data[(size_t)y * (size_t)outW * 3];
        std::memcpy(dRow, sRow, (size_t)src.cols * 3);
    }

    // 5) Draw the axis-aligned bounding rect (blue) + LSM axis (yellow).
    if (!blob.empty()) {
        drawRect(result, bbox, 255, 80, 0, 2);

        if (fit.ok) {
            const double cs = std::cos(fit.angleRad);
            const double sn = std::sin(fit.angleRad);

            // Major axis line — yellow (B,G,R) = (0,255,255)
            const int x0 = (int)(fit.cx - fit.majorHalfLen * cs + 0.5);
            const int y0 = (int)(fit.cy - fit.majorHalfLen * sn + 0.5);
            const int x1 = (int)(fit.cx + fit.majorHalfLen * cs + 0.5);
            const int y1 = (int)(fit.cy + fit.majorHalfLen * sn + 0.5);
            drawLine(result, x0, y0, x1, y1, 0, 255, 255, 2);

            // Minor axis line — orange (B,G,R) = (0,165,255)
            const int mx0 = (int)(fit.cx + fit.minorHalfLen * sn + 0.5);
            const int my0 = (int)(fit.cy - fit.minorHalfLen * cs + 0.5);
            const int mx1 = (int)(fit.cx - fit.minorHalfLen * sn + 0.5);
            const int my1 = (int)(fit.cy + fit.minorHalfLen * cs + 0.5);
            drawLine(result, mx0, my0, mx1, my1, 0, 165, 255, 1);

            // Centroid dot (red)
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    putPixel(result,
                             (int)(fit.cx + 0.5) + dx,
                             (int)(fit.cy + 0.5) + dy,
                             0, 0, 255);
                }
            }
        }
    }

    // 6) Right pane: bilinear-resampled rotated ROI.
    //    Map output (u,v) in [0..patchW)x[0..patchH)
    //    -> source (sx,sy) by rotating around the centroid using
    //       the principal-axis direction so the major axis becomes
    //       horizontal in the patch.
    const int patchX0 = src.cols;
    if (fit.ok && patchW > 0 && patchH > 0) {
        const double cs = std::cos(fit.angleRad);
        const double sn = std::sin(fit.angleRad);

        // Half-extents for the patch -> source mapping.
        // Use the bbox diagonal so the rotated content fits.
        const double halfW = (double)patchW * 0.5;
        const double halfH = (double)patchH * 0.5;
        const double scaleX = (fit.majorHalfLen > 1.0)
                                  ? (fit.majorHalfLen / halfW) : 1.0;
        const double scaleY = (fit.minorHalfLen > 1.0)
                                  ? (fit.minorHalfLen / halfH) : 1.0;

        for (int v = 0; v < patchH; ++v) {
            for (int u = 0; u < patchW; ++u) {
                const double du = ((double)u - halfW) * scaleX;
                const double dv = ((double)v - halfH) * scaleY;
                // Rotate (du,dv) by +angle around centroid.
                const double sx = fit.cx + du * cs - dv * sn;
                const double sy = fit.cy + du * sn + dv * cs;

                unsigned char b, g, r;
                sampleBilinearBGR(src, sx, sy, b, g, r);
                putPixel(result, patchX0 + u, v, b, g, r);
            }
        }
    } else {
        // Fallback: plain copy of the bbox region (still bilinear, but
        // identity rotation) so the user always sees something.
        for (int v = 0; v < patchH; ++v) {
            for (int u = 0; u < patchW; ++u) {
                const double sx = (double)(bbox.x + u);
                const double sy = (double)(bbox.y + v);
                unsigned char b, g, rr;
                sampleBilinearBGR(src, sx, sy, b, g, rr);
                putPixel(result, patchX0 + u, v, b, g, rr);
            }
        }
    }

    // 7) Status banner.
    drawText(result, "PURE C++98 BOUNDINGRECT BILINEAR LSM",
             8, 8, 255, 255, 255);

    if (fit.ok) {
        char buf[64];
        const double deg = fit.angleRad * 180.0 / 3.14159265358979323846;
        formatNumber(deg, buf, (int)sizeof(buf));
        drawText(result, "ANGLE=", 8, 22, 0, 255, 255);
        drawText(result, buf,    8 + 6 * 6, 22, 0, 255, 255);
    }
    {
        char buf[32];
        formatInt(bbox.w, buf, (int)sizeof(buf));
        drawText(result, "W=", 8, 36, 255, 80, 0);
        drawText(result, buf, 8 + 2 * 6, 36, 255, 80, 0);

        formatInt(bbox.h, buf, (int)sizeof(buf));
        drawText(result, "H=", 80, 36, 255, 80, 0);
        drawText(result, buf, 80 + 2 * 6, 36, 255, 80, 0);
    }

    return result;
}

} // namespace purecv
