#include "ImageProcessor.h"

#include "PureCV.h"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <cstdio>
#include <cstring>
#include <vector>

cv::Mat ImageProcessor::load(const std::string& path) {
    return cv::imread(path, cv::IMREAD_UNCHANGED);
}

bool ImageProcessor::save(const std::string& path, const cv::Mat& image) {
    if (image.empty()) {
        return false;
    }
    return cv::imwrite(path, image);
}

cv::Mat ImageProcessor::toGrayscale(const cv::Mat& src) {
    if (src.empty()) {
        return cv::Mat();
    }
    if (src.channels() == 1) {
        return src.clone();
    }
    cv::Mat gray;
    int code = (src.channels() == 4) ? cv::COLOR_BGRA2GRAY : cv::COLOR_BGR2GRAY;
    cv::cvtColor(src, gray, code);
    return gray;
}

cv::Mat ImageProcessor::toBinary(const cv::Mat& src, int threshold) {
    if (src.empty()) {
        return cv::Mat();
    }
    cv::Mat gray = toGrayscale(src);
    cv::Mat binary;
    cv::threshold(gray, binary, static_cast<double>(threshold), 255.0, cv::THRESH_BINARY);
    return binary;
}

cv::Mat ImageProcessor::convolve(const cv::Mat& src, const cv::Mat& kernel) {
    if (src.empty() || kernel.empty()) {
        return cv::Mat();
    }
    cv::Mat dst;
    cv::filter2D(src, dst, -1, kernel, cv::Point(-1, -1), 0.0, cv::BORDER_DEFAULT);
    return dst;
}

cv::Mat ImageProcessor::edgeDetect(const cv::Mat& src, int threshold) {
    if (src.empty()) {
        return cv::Mat();
    }
    cv::Mat gray = toGrayscale(src);
    cv::Mat blurred;
    cv::GaussianBlur(gray, blurred, cv::Size(3, 3), 0.0);

    int low = std::max(0, threshold);
    int high = std::min(255, low * 2);
    if (high <= low) {
        high = std::min(255, low + 1);
    }

    cv::Mat edges;
    cv::Canny(blurred, edges, static_cast<double>(low), static_cast<double>(high));
    return edges;
}

cv::Mat ImageProcessor::contourFindHullOpenCV(const cv::Mat& src, int threshold) {
    if (src.empty()) {
        return cv::Mat();
    }

    // 1) Gray + Gaussian blur to suppress noise.
    cv::Mat gray = toGrayscale(src);
    cv::Mat blurred;
    cv::GaussianBlur(gray, blurred, cv::Size(5, 5), 0.0);

    // 2) Binary mask (foreground = bright). Use INV when threshold is
    // very low so the user can still see something on dark-on-light
    // images, but stick to the literal threshold by default.
    cv::Mat binary;
    cv::threshold(blurred, binary, static_cast<double>(threshold), 255.0,
                  cv::THRESH_BINARY);

    // 3) findContours (RETR_EXTERNAL, simple chain approx).
    std::vector<std::vector<cv::Point> > contours;
    cv::findContours(binary, contours, cv::RETR_EXTERNAL,
                     cv::CHAIN_APPROX_SIMPLE);

    // 4) Build a BGR canvas from the source.
    cv::Mat display;
    if (src.channels() == 1) {
        cv::cvtColor(src, display, cv::COLOR_GRAY2BGR);
    } else if (src.channels() == 4) {
        cv::cvtColor(src, display, cv::COLOR_BGRA2BGR);
    } else {
        display = src.clone();
    }

    // 5) For each contour: draw it (green) + convex hull (red).
    int kept = 0;
    for (size_t i = 0; i < contours.size(); ++i) {
        const std::vector<cv::Point>& cnt = contours[i];
        const double area = cv::contourArea(cnt);
        if (area < 30.0) {
            continue;
        }
        ++kept;

        std::vector<std::vector<cv::Point> > one;
        one.push_back(cnt);
        cv::drawContours(display, one, 0, cv::Scalar(0, 255, 0), 2,
                         cv::LINE_AA);

        std::vector<cv::Point> hull;
        cv::convexHull(cnt, hull);
        std::vector<std::vector<cv::Point> > hullVec;
        hullVec.push_back(hull);
        cv::drawContours(display, hullVec, 0, cv::Scalar(0, 0, 255), 2,
                         cv::LINE_AA);
    }

    cv::putText(display,
                "OpenCV: findContours + convexHull (n=" +
                    std::to_string(kept) + ")",
                cv::Point(10, 24), cv::FONT_HERSHEY_SIMPLEX, 0.6,
                cv::Scalar(255, 255, 255), 1, cv::LINE_AA);
    return display;
}

// ─────────────────────────────────────────────────────────────────────────
// Pipeline 진입점 — Pipeline.cpp(C++98)에서 extern "C"로 호출된다.
// ─────────────────────────────────────────────────────────────────────────

namespace {

cv::Mat applyOperation(const cv::Mat& src, int opIndex, int threshold) {
    switch (opIndex) {
    case 0: return ImageProcessor::toGrayscale(src);
    case 1: return ImageProcessor::toBinary(src, threshold);
    case 2: {
        cv::Mat kernel = (cv::Mat_<float>(3, 3) <<
                          0, -1, 0, -1, 5, -1, 0, -1, 0);
        return ImageProcessor::convolve(src, kernel);
    }
    case 3: return ImageProcessor::edgeDetect(src, threshold);
    case 4: return ImageProcessor::contourFindHullOpenCV(src, threshold);
    case 5: return ImageProcessor::contourBoundingRectPureCpp(src, threshold);
    default: return src.clone();
    }
}

} // anonymous namespace

extern "C" int pipeline_processFile(const char* inputPath,
                                    const char* tempPath,
                                    int opIndex,
                                    int threshold)
{
    if (!inputPath || !tempPath) return -1;
    cv::Mat src = ImageProcessor::load(inputPath);
    if (src.empty()) return -2;
    cv::Mat dst = applyOperation(src, opIndex, threshold);
    if (dst.empty()) return -3;
    if (!ImageProcessor::save(tempPath, dst)) return -4;
    return 0;
}

extern "C" int pipeline_moveFile(const char* tempPath,
                                 const char* outputPath)
{
    if (!tempPath || !outputPath) return -1;
    // rename은 같은 파일시스템일 때만 동작. 실패 시 byte-copy로 폴백.
    if (std::rename(tempPath, outputPath) == 0) return 0;

    std::FILE* in = std::fopen(tempPath, "rb");
    if (!in) return -2;
    std::FILE* out = std::fopen(outputPath, "wb");
    if (!out) { std::fclose(in); return -3; }
    char buf[64 * 1024];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0) {
        if (std::fwrite(buf, 1, n, out) != n) {
            std::fclose(in); std::fclose(out);
            return -4;
        }
    }
    std::fclose(in);
    std::fclose(out);
    std::remove(tempPath);
    return 0;
}

cv::Mat ImageProcessor::contourBoundingRectPureCpp(const cv::Mat& src,
                                                   int threshold) {
    if (src.empty()) {
        return cv::Mat();
    }

    // Pack the input into a tightly-packed BGR / Gray buffer so the
    // pure-C++98 module never depends on cv::Mat striding.
    cv::Mat bgr;
    if (src.channels() == 1) {
        cv::cvtColor(src, bgr, cv::COLOR_GRAY2BGR);
    } else if (src.channels() == 4) {
        cv::cvtColor(src, bgr, cv::COLOR_BGRA2BGR);
    } else {
        bgr = src.clone();
    }
    if (!bgr.isContinuous()) {
        bgr = bgr.clone();
    }

    purecv::ImageU8 input;
    input.rows = bgr.rows;
    input.cols = bgr.cols;
    input.channels = 3;
    input.data.assign(bgr.data, bgr.data + (bgr.rows * bgr.cols * 3));

    purecv::ImageU8 out = purecv::contourBoundingRectLSM(input, threshold);

    cv::Mat result(out.rows, out.cols, CV_8UC3);
    if (!out.data.empty()) {
        std::memcpy(result.data, &out.data[0], out.data.size());
    }
    return result;
}
