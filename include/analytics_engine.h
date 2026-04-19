// ============================================================================
// analytics_engine.h — OpenCV Face & Motion Detection Engine
// ============================================================================
//
// Provides two lightweight detection algorithms selectable at runtime:
//
//   "face"   — Haar cascade frontal face detection
//              (grayscale → equalizeHist → detectMultiScale)
//
//   "motion" — MOG2 background subtraction
//              (apply → morphology → findContours → filter by area)
//
// Also provides frame annotation (bounding boxes, labels, stats overlay).
//
// ============================================================================
#pragma once

#include <string>
#include <vector>
#include <opencv2/core.hpp>
#include <opencv2/objdetect.hpp>
#include <opencv2/video/background_segm.hpp>
#include "config.h"

/// Result of processing a single frame.
struct DetectionResult {
    std::string            type;          ///< "face" or "motion"
    std::string            timestamp;     ///< ISO 8601 with milliseconds
    int                    objectCount = 0;
    std::vector<cv::Rect>  rois;          ///< Bounding boxes of detections
    double                 confidence = 0.0;
};

class AnalyticsEngine {
public:
    /// Initialise the engine according to config.
    /// @throws std::runtime_error if the Haar cascade cannot be loaded.
    explicit AnalyticsEngine(const AppConfig& config);

    /// Process one frame and return detections.
    DetectionResult process(const cv::Mat& frame);

    /// Draw bounding boxes, labels, and a status bar onto the frame.
    void annotate(cv::Mat& frame, const DetectionResult& result);

private:
    DetectionResult detectFaces(const cv::Mat& frame);
    DetectionResult detectMotion(const cv::Mat& frame);

    /// Returns the current UTC time as an ISO 8601 string.
    static std::string getCurrentTimestamp();

    std::string mode_;

    // ----- Face detection -----
    cv::CascadeClassifier faceCascade_;
    double scaleFactor_;
    int    minNeighbors_;
    int    minFaceSize_;

    // ----- Motion detection -----
    cv::Ptr<cv::BackgroundSubtractorMOG2> bgSubtractor_;
    int    motionThreshold_;
    double learningRate_;
};
