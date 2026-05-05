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

    // OpenCV path: findContours + convexHull on a binary mask
    // derived from `src` using `threshold`. Returns a BGR visualisation
    // with the original contour (green) and convex hull (red) drawn on
    // top of the source image.
    static cv::Mat contourFindHullOpenCV(const cv::Mat& src, int threshold);

    // Pure C++98 path: bounding rectangle + least-squares principal
    // axis, with a bilinear-resampled rotated ROI patch composited
    // beside the input. Implemented in PureCV.cpp.
    static cv::Mat contourBoundingRectPureCpp(const cv::Mat& src, int threshold);
};

#endif
