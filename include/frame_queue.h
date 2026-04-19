// ============================================================================
// frame_queue.h — Thread-Safe Bounded Frame Queue (Producer-Consumer)
// ============================================================================
//
// This is the core synchronisation primitive of the pipeline. It decouples
// the high-speed GStreamer streaming thread (producer) from the OpenCV
// processing thread (consumer), ensuring that the video never lags even
// when the analytics engine is busy.
//
// Design decisions:
//   • Bounded size — prevents unbounded memory growth
//   • Oldest-frame-drop — when full, the oldest frame is discarded so the
//     consumer always works on the most recent data
//   • Graceful shutdown — shutdown() unblocks any waiting pop() call
//
// ============================================================================
#pragma once

#include <queue>
#include <mutex>
#include <condition_variable>
#include <cstddef>
#include <opencv2/core.hpp>

class FrameQueue {
public:
    /// Construct a bounded queue.
    /// @param maxSize  Maximum number of frames to buffer (default 5).
    explicit FrameQueue(size_t maxSize = 5);

    // Non-copyable, non-movable (owns a mutex)
    FrameQueue(const FrameQueue&) = delete;
    FrameQueue& operator=(const FrameQueue&) = delete;

    /// Push a frame into the queue (producer side).
    /// If the queue is full, the **oldest** frame is dropped.
    /// This call never blocks — the producer must stay fast.
    void push(cv::Mat frame);

    /// Pop a frame from the queue (consumer side).
    /// Blocks until a frame is available or shutdown() is called.
    /// @param[out] frame  Receives the dequeued frame.
    /// @return true if a frame was returned, false if the queue was shut down.
    bool pop(cv::Mat& frame);

    /// Signal all waiting consumers to wake up and exit.
    /// After this call, pop() will return false.
    void shutdown();

    /// Current number of frames in the queue (approximate, for diagnostics).
    size_t size() const;

    /// Check whether shutdown has been requested.
    bool isShutdown() const;

private:
    std::queue<cv::Mat>     queue_;
    mutable std::mutex      mutex_;
    std::condition_variable condVar_;
    size_t                  maxSize_;
    bool                    shutdownFlag_ = false;
};
