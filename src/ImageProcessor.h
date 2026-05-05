#ifndef IMAGE_PROCESSOR_H
#define IMAGE_PROCESSOR_H

#include <opencv2/core.hpp>
#include <string>

class ImageProcessor {
public:
    static cv::Mat load(const std::string& path);
    static bool save(const std::string& path, const cv::Mat& image);

    static cv::Mat toGrayscale(const cv::Mat& src);
    static cv::Mat toBinary(const cv::Mat& src, int threshold);
    static cv::Mat convolve(const cv::Mat& src, const cv::Mat& kernel);
    static cv::Mat edgeDetect(const cv::Mat& src, int threshold);
};

#endif
