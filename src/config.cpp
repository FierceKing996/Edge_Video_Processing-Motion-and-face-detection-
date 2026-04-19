// ============================================================================
// config.cpp — JSON Configuration Loader
// ============================================================================

#include "config.h"
#include <fstream>
#include <stdexcept>
#include <iostream>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

AppConfig loadConfig(const std::string& path) {
    AppConfig config;  // starts with all defaults

    std::ifstream file(path);
    if (!file.is_open()) {
        std::cerr << "[WARN] Config file '" << path
                  << "' not found. Using defaults." << std::endl;
        return config;
    }

    json j;
    try {
        file >> j;
    } catch (const json::parse_error& e) {
        throw std::runtime_error(
            "Failed to parse config file '" + path + "': " + e.what());
    }

    // --- Top-level settings ---
    if (j.contains("rtsp_url"))        config.rtspUrl        = j["rtsp_url"].get<std::string>();
    if (j.contains("use_test_source")) config.useTestSource   = j["use_test_source"].get<bool>();
    if (j.contains("use_webcam"))      config.useWebcam       = j["use_webcam"].get<bool>();
    if (j.contains("detection_mode"))  config.detectionMode   = j["detection_mode"].get<std::string>();
    if (j.contains("display_output"))  config.displayOutput   = j["display_output"].get<bool>();
    if (j.contains("queue_max_size"))  config.queueMaxSize    = j["queue_max_size"].get<size_t>();

    // --- Motion detection ---
    if (j.contains("motion")) {
        auto& m = j["motion"];
        if (m.contains("threshold"))     config.motion.threshold    = m["threshold"].get<int>();
        if (m.contains("learning_rate")) config.motion.learningRate = m["learning_rate"].get<double>();
    }

    // --- Face detection ---
    if (j.contains("face")) {
        auto& f = j["face"];
        if (f.contains("cascade_path"))  config.face.cascadePath  = f["cascade_path"].get<std::string>();
        if (f.contains("scale_factor"))  config.face.scaleFactor  = f["scale_factor"].get<double>();
        if (f.contains("min_neighbors")) config.face.minNeighbors = f["min_neighbors"].get<int>();
        if (f.contains("min_face_size")) config.face.minFaceSize  = f["min_face_size"].get<int>();
    }

    // --- MongoDB ---
    if (j.contains("mongodb")) {
        auto& db = j["mongodb"];
        if (db.contains("uri"))        config.mongodb.uri        = db["uri"].get<std::string>();
        if (db.contains("database"))   config.mongodb.database   = db["database"].get<std::string>();
        if (db.contains("collection")) config.mongodb.collection = db["collection"].get<std::string>();
    }

    return config;
}
