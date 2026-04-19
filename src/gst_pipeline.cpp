// ============================================================================
// gst_pipeline.cpp — GStreamer Video Pipeline Implementation
// ============================================================================
//
// Lifecycle:
//   1. buildPipelineString() creates the pipeline description
//   2. start() parses it with gst_parse_launch, configures appsink, plays
//   3. GStreamer's internal threads deliver frames via onNewSample callback
//   4. stop() sends EOS, transitions to NULL, releases resources
//
// The onNewSample callback is the PRODUCER in our producer-consumer model.
// It must be as fast as possible — just extract the frame, clone it, push.
//
// ============================================================================

#include "gst_pipeline.h"
#include <iostream>
#include <gst/app/gstappsink.h>

// ============================================================================
// Construction / Destruction
// ============================================================================

VideoPipeline::VideoPipeline(const AppConfig& config, FrameQueue& queue)
    : frameQueue_(queue), config_(config) {
}

VideoPipeline::~VideoPipeline() {
    stop();
}

// ============================================================================
// Pipeline String Builder
// ============================================================================

std::string VideoPipeline::buildPipelineString() const {
    std::string source;

    if (config_.useTestSource) {
        // Synthetic test pattern — no hardware required.
        // "ball" pattern provides a moving object for motion detection testing.
        source = "videotestsrc pattern=ball is-live=true";
    } else if (config_.useWebcam) {
        // Local webcam — uses platform-appropriate source element.
        // autovideosrc picks DirectShow/MediaFoundation on Windows,
        // v4l2 on Linux, avfvideosrc on macOS.
        source = "autovideosrc";
    } else {
        // RTSP IP camera — full decode pipeline.
        source = "rtspsrc location=" + config_.rtspUrl + " latency=100"
                 " ! rtph264depay ! h264parse ! avdec_h264";
    }

    // All paths converge: convert to BGR for OpenCV, feed into appsink.
    return source
        + " ! videoconvert"
        + " ! video/x-raw,format=BGR"
        + " ! appsink name=sink emit-signals=true sync=false max-buffers=3 drop=false";
}

// ============================================================================
// Start / Stop
// ============================================================================

bool VideoPipeline::start() {
    std::string pipelineStr = buildPipelineString();
    std::cout << "[GST] Pipeline: " << pipelineStr << std::endl;

    // Parse the pipeline description string.
    GError* error = nullptr;
    pipeline_ = gst_parse_launch(pipelineStr.c_str(), &error);

    if (error) {
        std::cerr << "[GST] Pipeline parse error: " << error->message << std::endl;
        g_error_free(error);
        return false;
    }

    if (!pipeline_) {
        std::cerr << "[GST] Failed to create pipeline" << std::endl;
        return false;
    }

    // Retrieve the appsink element by name.
    appsink_ = gst_bin_get_by_name(GST_BIN(pipeline_), "sink");
    if (!appsink_) {
        std::cerr << "[GST] Could not find 'sink' element in pipeline" << std::endl;
        gst_object_unref(pipeline_);
        pipeline_ = nullptr;
        return false;
    }

    // Connect the new-sample signal — this is called from GStreamer's
    // streaming thread every time a fully decoded frame is available.
    g_signal_connect(appsink_, "new-sample",
                     G_CALLBACK(onNewSample), &frameQueue_);

    // Transition to PLAYING.
    GstStateChangeReturn ret = gst_element_set_state(pipeline_, GST_STATE_PLAYING);
    if (ret == GST_STATE_CHANGE_FAILURE) {
        std::cerr << "[GST] Unable to set the pipeline to PLAYING state" << std::endl;
        gst_object_unref(appsink_);
        gst_object_unref(pipeline_);
        appsink_  = nullptr;
        pipeline_ = nullptr;
        return false;
    }

    running_ = true;
    std::cout << "[GST] Pipeline is PLAYING" << std::endl;
    return true;
}

void VideoPipeline::stop() {
    if (!pipeline_ || !running_) return;

    std::cout << "[GST] Stopping pipeline..." << std::endl;

    // Send End-Of-Stream for a clean shutdown.
    gst_element_send_event(pipeline_, gst_event_new_eos());

    // Transition to NULL — releases all resources.
    gst_element_set_state(pipeline_, GST_STATE_NULL);

    if (appsink_) {
        gst_object_unref(appsink_);
        appsink_ = nullptr;
    }

    gst_object_unref(pipeline_);
    pipeline_ = nullptr;
    running_  = false;

    std::cout << "[GST] Pipeline stopped" << std::endl;
}

bool VideoPipeline::isRunning() const {
    return running_.load();
}

// ============================================================================
// Appsink Callback — THE PRODUCER
// ============================================================================
//
// This function runs on GStreamer's STREAMING THREAD.  It must be fast:
//   1. Pull the sample from the appsink
//   2. Map the buffer to get raw pixel data
//   3. Wrap it in a cv::Mat
//   4. CLONE the Mat (critical — buffer memory is released after unmap)
//   5. Push the clone into the thread-safe FrameQueue
//   6. Clean up GStreamer resources
//
// Total cost: one memcpy (the clone).  Everything else is pointer ops.
//
// ============================================================================

GstFlowReturn VideoPipeline::onNewSample(GstElement* sink, gpointer data) {
    auto* queue = static_cast<FrameQueue*>(data);

    // Pull the sample from appsink.
    GstSample* sample = gst_app_sink_pull_sample(GST_APP_SINK(sink));
    if (!sample) {
        std::cerr << "[GST] Failed to pull sample" << std::endl;
        return GST_FLOW_ERROR;
    }

    // Get buffer and caps (format metadata).
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstCaps*   caps   = gst_sample_get_caps(sample);

    if (!buffer || !caps) {
        gst_sample_unref(sample);
        return GST_FLOW_ERROR;
    }

    // Extract frame dimensions from caps.
    GstStructure* s = gst_caps_get_structure(caps, 0);
    int width  = 0;
    int height = 0;
    gst_structure_get_int(s, "width",  &width);
    gst_structure_get_int(s, "height", &height);

    if (width <= 0 || height <= 0) {
        gst_sample_unref(sample);
        return GST_FLOW_ERROR;
    }

    // Map the buffer to access raw pixel data.
    GstMapInfo map;
    if (!gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        gst_sample_unref(sample);
        return GST_FLOW_ERROR;
    }

    // Wrap the raw data in a cv::Mat (no copy yet — just a header).
    // Format is BGR (3 channels, 8-bit unsigned) as specified in the caps filter.
    cv::Mat frame(height, width, CV_8UC3, map.data);

    // CRITICAL: clone() performs a deep copy.  We must own the pixel data
    // because gst_buffer_unmap releases the underlying memory.
    queue->push(frame.clone());

    // Release GStreamer resources.
    gst_buffer_unmap(buffer, &map);
    gst_sample_unref(sample);

    return GST_FLOW_OK;
}
