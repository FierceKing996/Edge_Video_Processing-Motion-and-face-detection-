// ============================================================================
// main.cpp — Edge Video Analytics Pipeline Entry Point
// ============================================================================
//
// This is the orchestrator that wires together all components:
//
//   ┌───────────────┐     ┌───────────────┐     ┌───────────────┐
//   │  GStreamer     │     │  Thread-Safe   │     │  Consumer     │
//   │  Pipeline      ├────►│  FrameQueue    ├────►│  Thread       │
//   │  (Producer)   │     │  (Bounded, 5)  │     │  (OpenCV +    │
//   │               │     │               │     │   MongoDB +   │
//   │               │     │               │     │   Display)    │
//   └───────────────┘     └───────────────┘     └───────────────┘
//
// Threading Model:
//   • GStreamer streaming thread — pushes frames (via appsink callback)
//   • Consumer thread (std::thread) — pops frames, runs detection, logs, displays
//   • Main thread — monitors for shutdown signals (SIGINT / Ctrl+C)
//
// ============================================================================

#include <iostream>
#include <thread>
#include <atomic>
#include <chrono>
#include <csignal>
#include <string>

#include <gst/gst.h>
#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>
#include <mongocxx/instance.hpp>

#include "config.h"
#include "frame_queue.h"
#include "gst_pipeline.h"
#include "analytics_engine.h"
#include "db_logger.h"

// ============================================================================
// Global shutdown flag (set by signal handler, read by all threads)
// ============================================================================
static std::atomic<bool> g_running{true};

static void signalHandler(int signum) {
    (void)signum;
    std::cout << "\n[SHUTDOWN] Signal received — initiating graceful shutdown...\n";
    g_running = false;
}

// ============================================================================
// Main
// ============================================================================

int main(int argc, char* argv[]) {
    // ----- Banner -----
    std::cout << "\n";
    std::cout << "  ╔══════════════════════════════════════════════╗\n";
    std::cout << "  ║   Edge Video Analytics Pipeline  v1.0       ║\n";
    std::cout << "  ║   Real-Time Face / Motion Detection         ║\n";
    std::cout << "  ║   GStreamer + OpenCV + MongoDB               ║\n";
    std::cout << "  ╚══════════════════════════════════════════════╝\n";
    std::cout << "\n";

    // ----- Signal handling -----
    std::signal(SIGINT, signalHandler);
#ifndef _WIN32
    std::signal(SIGTERM, signalHandler);
#endif

    // ===================================================================
    // 1. Load Configuration
    // ===================================================================
    std::string configPath = (argc > 1) ? argv[1] : "config.json";
    std::cout << "[INIT] Loading config: " << configPath << "\n";

    AppConfig config;
    try {
        config = loadConfig(configPath);
    } catch (const std::exception& e) {
        std::cerr << "[ERROR] " << e.what() << "\n";
        return 1;
    }

    std::cout << "[INIT] Detection mode : " << config.detectionMode << "\n";
    std::cout << "[INIT] Video source   : "
              << (config.useTestSource ? "Test Pattern" :
                  (config.useWebcam    ? "Webcam"       : "RTSP"))
              << "\n";
    std::cout << "[INIT] Queue size     : " << config.queueMaxSize << "\n";
    std::cout << "[INIT] Live preview   : "
              << (config.displayOutput ? "Enabled" : "Disabled") << "\n";

    // ===================================================================
    // 2. Initialise GStreamer
    // ===================================================================
    gst_init(&argc, &argv);
    std::cout << "[INIT] GStreamer initialised\n";

    // ===================================================================
    // 3. Initialise MongoDB C++ Driver (must happen once, before any usage)
    // ===================================================================
    mongocxx::instance mongoInstance{};

    // ===================================================================
    // 4. Create Pipeline Components
    // ===================================================================
    FrameQueue      frameQueue(config.queueMaxSize);
    VideoPipeline   pipeline(config, frameQueue);
    AnalyticsEngine engine(config);  // may throw if cascade not found
    DbLogger        logger(config.mongodb.uri,
                           config.mongodb.database,
                           config.mongodb.collection);

    // ===================================================================
    // 5. Connect to MongoDB
    // ===================================================================
    if (!logger.connect()) {
        std::cerr << "[WARN] MongoDB unavailable — events will NOT be logged.\n";
        std::cerr << "[WARN] The video pipeline will still run normally.\n";
    }

    // ===================================================================
    // 6. Start GStreamer Pipeline
    // ===================================================================
    if (!pipeline.start()) {
        std::cerr << "[ERROR] Failed to start video pipeline. Exiting.\n";
        return 1;
    }

    std::cout << "\n";
    std::cout << "  ┌──────────────────────────────────────────┐\n";
    std::cout << "  │  Pipeline is LIVE.                       │\n";
    std::cout << "  │  Press 'q' or ESC in the preview window  │\n";
    std::cout << "  │  or Ctrl+C to stop.                      │\n";
    std::cout << "  └──────────────────────────────────────────┘\n";
    std::cout << "\n";

    // ===================================================================
    // 7. Consumer Thread — the CONSUMER in the producer-consumer pattern
    // ===================================================================
    //
    // This thread:
    //   a) Pops frames from the bounded FrameQueue (blocks when empty)
    //   b) Runs OpenCV face/motion detection
    //   c) Logs detection events to MongoDB (if connected)
    //   d) Annotates the frame with bounding boxes and statistics
    //   e) Displays the annotated frame in a live preview window
    //
    // The FrameQueue's pop() will return false when shutdown() is called,
    // causing this loop to exit cleanly.
    //
    std::thread consumerThread([&]() {
        cv::Mat frame;
        int     frameCount  = 0;
        int     totalEvents = 0;
        double  fps         = 0.0;
        auto    fpsStart    = std::chrono::steady_clock::now();

        while (g_running.load()) {
            // Block until a frame is available (or shutdown)
            if (!frameQueue.pop(frame)) {
                break;
            }

            // ---- Analytics ----
            DetectionResult result = engine.process(frame);

            // ---- Log to MongoDB (only when something was detected) ----
            if (result.objectCount > 0) {
                logger.logEvent(result);
                totalEvents++;
            }

            // ---- Annotate the frame ----
            engine.annotate(frame, result);

            // ---- FPS counter ----
            frameCount++;
            auto now     = std::chrono::steady_clock::now();
            double elapsed = std::chrono::duration<double>(now - fpsStart).count();
            if (elapsed >= 1.0) {
                fps        = frameCount / elapsed;
                frameCount = 0;
                fpsStart   = now;
            }

            // Overlay HUD (heads-up display)
            // Background bar at the top
            cv::rectangle(frame,
                          cv::Point(0, 0),
                          cv::Point(280, 100),
                          cv::Scalar(30, 30, 30), cv::FILLED);
            cv::rectangle(frame,
                          cv::Point(0, 0),
                          cv::Point(280, 100),
                          cv::Scalar(0, 200, 200), 1);

            cv::putText(frame,
                        "FPS: " + std::to_string(static_cast<int>(fps)),
                        cv::Point(10, 25),
                        cv::FONT_HERSHEY_SIMPLEX, 0.6,
                        cv::Scalar(0, 255, 0), 2);

            cv::putText(frame,
                        "Events Logged: " + std::to_string(totalEvents),
                        cv::Point(10, 55),
                        cv::FONT_HERSHEY_SIMPLEX, 0.6,
                        cv::Scalar(0, 200, 255), 2);

            cv::putText(frame,
                        "Queue: " + std::to_string(frameQueue.size()) +
                            "/" + std::to_string(config.queueMaxSize),
                        cv::Point(10, 85),
                        cv::FONT_HERSHEY_SIMPLEX, 0.6,
                        cv::Scalar(200, 200, 200), 2);

            // ---- Live preview ----
            if (config.displayOutput) {
                cv::imshow("Edge Video Analytics", frame);
                int key = cv::waitKey(1) & 0xFF;
                if (key == 'q' || key == 27) {   // 'q' or ESC
                    g_running = false;
                    break;
                }
            }
        }

        std::cout << "[CONSUMER] Thread exiting. Total events logged: "
                  << totalEvents << "\n";
    });

    // ===================================================================
    // 8. Main Thread — wait for shutdown signal
    // ===================================================================
    while (g_running.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    // ===================================================================
    // 9. Graceful Shutdown Sequence
    // ===================================================================
    std::cout << "[SHUTDOWN] Stopping GStreamer pipeline...\n";
    pipeline.stop();

    std::cout << "[SHUTDOWN] Draining frame queue...\n";
    frameQueue.shutdown();

    std::cout << "[SHUTDOWN] Waiting for consumer thread...\n";
    if (consumerThread.joinable()) {
        consumerThread.join();
    }

    std::cout << "[SHUTDOWN] Closing database connection...\n";
    logger.close();

    if (config.displayOutput) {
        cv::destroyAllWindows();
    }

    std::cout << "\n  Goodbye!\n\n";
    return 0;
}
