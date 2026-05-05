#include "ImageProcessor.h"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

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
