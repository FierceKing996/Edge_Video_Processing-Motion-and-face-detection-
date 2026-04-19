// ============================================================================
// config.h — Application Configuration
// ============================================================================
#pragma once

#include <string>
#include <cstddef>

/// Motion detection configuration parameters.
struct MotionConfig {
    int threshold       = 5000;     ///< Minimum contour area to count as motion
    double learningRate = 0.01;     ///< Background model learning rate (0 = never, 1 = instant)
};

/// Face detection configuration parameters.
struct FaceConfig {
    std::string cascadePath = "data/haarcascade_frontalface_alt.xml";
    double scaleFactor      = 1.1;  ///< Image scale reduction per detection pass
    int minNeighbors        = 5;    ///< Min neighbors for a valid detection
    int minFaceSize         = 30;   ///< Minimum face size in pixels
};

/// MongoDB connection configuration.
struct MongoConfig {
    std::string uri        = "mongodb://localhost:27017";
    std::string database   = "edge_analytics";
    std::string collection = "events";
};

/// Top-level application configuration loaded from config.json.
struct AppConfig {
    // Video source (priority: useTestSource > useWebcam > rtspUrl)
    std::string rtspUrl  = "rtsp://admin:password@192.168.1.100:554/stream";
    bool useTestSource   = false;
    bool useWebcam       = true;

    // Processing
    std::string detectionMode = "face";   ///< "face" or "motion"
    bool displayOutput        = true;      ///< Show live preview window
    size_t queueMaxSize       = 5;         ///< Max frames in producer-consumer queue

    // Sub-configurations
    MotionConfig motion;
    FaceConfig face;
    MongoConfig mongodb;
};

/// Load configuration from a JSON file.
/// Missing keys use the defaults defined in AppConfig.
/// @throws std::runtime_error on file read or parse errors.
AppConfig loadConfig(const std::string& path);
