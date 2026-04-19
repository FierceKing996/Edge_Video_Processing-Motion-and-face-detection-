// ============================================================================
// analytics_engine.cpp — OpenCV Face & Motion Detection Implementation
// ============================================================================

#include "analytics_engine.h"
#include <iostream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <ctime>
#include <opencv2/imgproc.hpp>

// ============================================================================
// Construction
// ============================================================================

AnalyticsEngine::AnalyticsEngine(const AppConfig& config)
    : mode_(config.detectionMode)
    , scaleFactor_(config.face.scaleFactor)
    , minNeighbors_(config.face.minNeighbors)
    , minFaceSize_(config.face.minFaceSize)
    , motionThreshold_(config.motion.threshold)
    , learningRate_(config.motion.learningRate)
{
    if (mode_ == "face") {
        // Load the Haar cascade classifier for frontal face detection.
        std::string cascadePath = config.face.cascadePath;

        if (!faceCascade_.load(cascadePath)) {
            // Fallback: try the OpenCV data directory
            std::string fallback = cv::samples::findFile(
                "haarcascades/haarcascade_frontalface_alt.xml", false);
            
            if (fallback.empty() || !faceCascade_.load(fallback)) {
                throw std::runtime_error(
                    "Cannot load face cascade from '" + cascadePath + "'. "
                    "Ensure the file exists or OpenCV data directory is set.");
            }
            std::cout << "[ANALYTICS] Loaded cascade from OpenCV data: "
                      << fallback << std::endl;
        } else {
            std::cout << "[ANALYTICS] Loaded cascade: " << cascadePath << std::endl;
        }
    } else if (mode_ == "motion") {
        // Create the MOG2 background subtractor.
        // history=500 frames, varThreshold=16, detectShadows=true
        bgSubtractor_ = cv::createBackgroundSubtractorMOG2(500, 16.0, true);
        std::cout << "[ANALYTICS] Motion detection initialised (MOG2)" << std::endl;
    } else {
        throw std::runtime_error("Unknown detection mode: " + mode_);
    }
}

// ============================================================================
// Frame Processing — Dispatcher
// ============================================================================

DetectionResult AnalyticsEngine::process(const cv::Mat& frame) {
    if (mode_ == "face") {
        return detectFaces(frame);
    } else {
        return detectMotion(frame);
    }
}

// ============================================================================
// Face Detection (Haar Cascade)
// ============================================================================
//
// Algorithm:
//   1. Convert BGR → Grayscale (reduces data 3x, cascade works on gray)
//   2. Histogram equalisation for lighting normalisation
//   3. detectMultiScale with configurable parameters
//   4. Each detection is a cv::Rect bounding box
//
// ============================================================================

DetectionResult AnalyticsEngine::detectFaces(const cv::Mat& frame) {
    DetectionResult result;
    result.type      = "face";
    result.timestamp = getCurrentTimestamp();

    // Pre-processing: grayscale + contrast normalisation
    cv::Mat gray;
    cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
    cv::equalizeHist(gray, gray);

    // Multi-scale detection
    std::vector<cv::Rect> faces;
    faceCascade_.detectMultiScale(
        gray,
        faces,
        scaleFactor_,                              // scale factor per level
        minNeighbors_,                             // min neighbours for valid detection
        0,                                         // flags (unused in newer OpenCV)
        cv::Size(minFaceSize_, minFaceSize_)        // minimum face size
    );

    result.objectCount = static_cast<int>(faces.size());
    result.rois        = std::move(faces);
    result.confidence  = result.objectCount > 0 ? 1.0 : 0.0;

    return result;
}

// ============================================================================
// Motion Detection (MOG2 Background Subtraction)
// ============================================================================
//
// Algorithm:
//   1. Apply MOG2 background subtractor → foreground mask
//   2. Morphological erode to remove small noise pixels
//   3. Morphological dilate (2 iterations) to fill gaps in detected objects
//   4. Find external contours
//   5. Filter by area threshold — only large contours count as motion
//
// ============================================================================

DetectionResult AnalyticsEngine::detectMotion(const cv::Mat& frame) {
    DetectionResult result;
    result.type      = "motion";
    result.timestamp = getCurrentTimestamp();

    // Apply background subtraction
    cv::Mat fgMask;
    bgSubtractor_->apply(frame, fgMask, learningRate_);

    // Morphological cleanup: remove salt-and-pepper noise, then fill holes
    cv::Mat kernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(5, 5));
    cv::erode(fgMask, fgMask, kernel, cv::Point(-1, -1), 1);
    cv::dilate(fgMask, fgMask, kernel, cv::Point(-1, -1), 2);

    // Find contours of foreground regions
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(fgMask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    // Filter by area — only significant motion events
    for (const auto& contour : contours) {
        double area = cv::contourArea(contour);
        if (area > motionThreshold_) {
            result.rois.push_back(cv::boundingRect(contour));
        }
    }

    result.objectCount = static_cast<int>(result.rois.size());
    result.confidence  = result.objectCount > 0 ? 1.0 : 0.0;

    return result;
}

// ============================================================================
// Frame Annotation
// ============================================================================

void AnalyticsEngine::annotate(cv::Mat& frame, const DetectionResult& result) {
    // Colour scheme: green for faces, red for motion
    cv::Scalar boxColour;
    cv::Scalar textColour;
    std::string label;

    if (result.type == "face") {
        boxColour  = cv::Scalar(0, 255, 0);       // Green
        textColour = cv::Scalar(0, 255, 0);
        label      = "Face";
    } else {
        boxColour  = cv::Scalar(0, 0, 255);       // Red
        textColour = cv::Scalar(0, 0, 255);
        label      = "Motion";
    }

    // Draw bounding boxes and labels
    for (const auto& roi : result.rois) {
        cv::rectangle(frame, roi, boxColour, 2);

        // Label background for readability
        int baseline = 0;
        cv::Size textSize = cv::getTextSize(
            label, cv::FONT_HERSHEY_SIMPLEX, 0.5, 1, &baseline);
        cv::Point textOrg(roi.x, roi.y - 5);

        if (textOrg.y < textSize.height) {
            textOrg.y = roi.y + roi.height + textSize.height + 5;
        }

        cv::rectangle(frame,
                      cv::Point(textOrg.x, textOrg.y - textSize.height - 2),
                      cv::Point(textOrg.x + textSize.width, textOrg.y + 2),
                      boxColour, cv::FILLED);
        cv::putText(frame, label, textOrg,
                    cv::FONT_HERSHEY_SIMPLEX, 0.5,
                    cv::Scalar(0, 0, 0), 1);   // black text on coloured bg
    }

    // Status bar at the bottom
    std::string statusText = result.type + ": " +
                             std::to_string(result.objectCount) + " detected";
    int barHeight = 30;
    cv::rectangle(frame,
                  cv::Point(0, frame.rows - barHeight),
                  cv::Point(frame.cols, frame.rows),
                  cv::Scalar(40, 40, 40), cv::FILLED);
    cv::putText(frame, statusText,
                cv::Point(10, frame.rows - 8),
                cv::FONT_HERSHEY_SIMPLEX, 0.6,
                cv::Scalar(255, 255, 255), 1);
}

// ============================================================================
// Timestamp Utility
// ============================================================================

std::string AnalyticsEngine::getCurrentTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto timeT = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  now.time_since_epoch()) % 1000;

    std::tm utcTm;
#ifdef _WIN32
    gmtime_s(&utcTm, &timeT);
#else
    gmtime_r(&timeT, &utcTm);
#endif

    std::ostringstream oss;
    oss << std::put_time(&utcTm, "%Y-%m-%dT%H:%M:%S")
        << '.' << std::setfill('0') << std::setw(3) << ms.count()
        << 'Z';
    return oss.str();
}
