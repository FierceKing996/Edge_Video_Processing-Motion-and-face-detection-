// ============================================================================
// gst_pipeline.h — GStreamer Video Pipeline Wrapper
// ============================================================================
//
// Manages the GStreamer pipeline lifecycle:
//   1. Builds a pipeline string based on config (RTSP / Webcam / Test pattern)
//   2. Configures an appsink to emit raw BGR frames
//   3. On each new frame, the appsink callback extracts the data into a
//      cv::Mat and pushes it into the FrameQueue (producer role)
//
// ============================================================================
#pragma once

#include <string>
#include <atomic>
#include <gst/gst.h>
#include "config.h"
#include "frame_queue.h"

class VideoPipeline {
public:
    /// Construct a pipeline from config. Frames are pushed to `queue`.
    VideoPipeline(const AppConfig& config, FrameQueue& queue);
    ~VideoPipeline();

    // Non-copyable
    VideoPipeline(const VideoPipeline&) = delete;
    VideoPipeline& operator=(const VideoPipeline&) = delete;

    /// Parse and start the GStreamer pipeline.
    /// @return true on success.
    bool start();

    /// Send EOS, transition to NULL, and release all GStreamer resources.
    void stop();

    /// Whether the pipeline is currently in PLAYING state.
    bool isRunning() const;

private:
    /// Called by GStreamer's streaming thread when a new frame arrives.
    /// This is the **producer** in the producer-consumer pattern.
    static GstFlowReturn onNewSample(GstElement* sink, gpointer data);

    /// Build the pipeline description string from the current config.
    std::string buildPipelineString() const;

    GstElement*       pipeline_  = nullptr;
    GstElement*       appsink_   = nullptr;
    FrameQueue&       frameQueue_;
    AppConfig         config_;
    std::atomic<bool> running_{false};
};
