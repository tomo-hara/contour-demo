#include "ImageProcessor.h"

bool ImageProcessor::load(const std::string& path) {
    m_original = cv::imread(path, cv::IMREAD_COLOR);
    return !m_original.empty();
}

bool ImageProcessor::save(const std::string& path) {
    if (m_result.empty()) return false;
    return cv::imwrite(path, m_result);
}

cv::Mat ImageProcessor::toGrayscale() {
    cv::Mat gray;
    cv::cvtColor(m_original, gray, cv::COLOR_BGR2GRAY);
    m_result = gray;
    return m_result;
}

cv::Mat ImageProcessor::toBinary(int threshold) {
    cv::Mat gray = toGrayscale();
    cv::Mat binary;
    cv::threshold(gray, binary, threshold, 255, cv::THRESH_BINARY);
    m_result = binary;
    return m_result;
}

cv::Mat ImageProcessor::convolve(const cv::Mat& kernel) {
    cv::Mat out;
    cv::filter2D(m_original, out, -1, kernel);
    m_result = out;
    return m_result;
}

cv::Mat ImageProcessor::edgeDetect() {
    cv::Mat gray, edges;
    cv::cvtColor(m_original, gray, cv::COLOR_BGR2GRAY);
    cv::Canny(gray, edges, 50, 150);
    m_result = edges;
    return m_result;
}