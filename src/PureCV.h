#ifndef PURECV_H
#define PURECV_H

// This header is included by C++17 translation units (ImageProcessor.cpp),
// but the implementation file PureCV.cpp is compiled as strict C++98 (set
// in CMakeLists.txt via set_source_files_properties).
//
// We therefore keep this interface dependency-free: only <vector> and
// plain integer types. No cv::Mat, no Qt, no C++11 features.

#include <vector>

namespace purecv {

// Tightly-packed image buffer. `data` size = rows * cols * channels.
// Row stride is implicit: cols * channels.
struct ImageU8 {
    int rows;
    int cols;
    int channels; // 1 = gray, 3 = BGR
    std::vector<unsigned char> data;

    ImageU8() : rows(0), cols(0), channels(0) {}
};

// Top-level entry point used by ImageProcessor::contourBoundingRectPureCpp.
// `src` must be a 3-channel BGR image. `threshold` is the binarisation
// threshold (0..255) shared with the rest of the UI.
//
// Returns a BGR visualisation that, by convention, is twice as wide as
// the input: left half = original with overlays (axis-aligned bbox in
// blue, LSM principal axis in yellow), right half = bilinear-resampled
// rotated ROI of the largest detected contour, rotated so its principal
// axis is horizontal.
ImageU8 contourBoundingRectLSM(const ImageU8& src, int threshold);

} // namespace purecv

#endif
