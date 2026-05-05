#pragma once
#include <opencv2/opencv.hpp>
#include <string>

class ImageProcessor {
public:
    // 로드 / 저장
    bool        load(const std::string& path);
    bool        save(const std::string& path);

    // 처리 함수
    cv::Mat     toBinary(int threshold = 128);
    cv::Mat     convolve(const cv::Mat& kernel);
    cv::Mat     toGrayscale();
    cv::Mat     edgeDetect(); // Canny

    // 현재 이미지 반환
    cv::Mat     getOriginal() const { return m_original; }
    cv::Mat     getResult()   const { return m_result; }
    bool        isLoaded()    const { return !m_original.empty(); }

private:
    cv::Mat m_original;
    cv::Mat m_result;
};