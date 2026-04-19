// ============================================================================
// frame_queue.cpp — Thread-Safe Bounded Frame Queue Implementation
// ============================================================================
//
// This is the heart of the producer-consumer optimisation.
//
// The GStreamer streaming thread (producer) calls push() at camera frame rate
// (e.g. 30 fps).  The OpenCV processing thread (consumer) calls pop() which
// may be slower.  The bounded queue with oldest-frame-drop ensures:
//   - The producer is NEVER blocked (push is always fast)
//   - Memory usage is bounded (at most maxSize frames)
//   - The consumer always gets the freshest available frame
//   - Graceful shutdown is possible via shutdown()
//
// ============================================================================

#include "frame_queue.h"

FrameQueue::FrameQueue(size_t maxSize)
    : maxSize_(maxSize > 0 ? maxSize : 1) {
}

void FrameQueue::push(cv::Mat frame) {
    std::lock_guard<std::mutex> lock(mutex_);

    // Drop the oldest frame if we're at capacity.
    // This is a deliberate design choice: in real-time video analytics
    // it is better to skip old frames than to accumulate latency.
    if (queue_.size() >= maxSize_) {
        queue_.pop();
    }

    queue_.push(std::move(frame));
    condVar_.notify_one();
}

bool FrameQueue::pop(cv::Mat& frame) {
    std::unique_lock<std::mutex> lock(mutex_);

    // Block until a frame is available or shutdown is requested.
    // Using a predicate to guard against spurious wakeups.
    condVar_.wait(lock, [this]() {
        return !queue_.empty() || shutdownFlag_;
    });

    // If we woke up due to shutdown and the queue is empty, signal the
    // consumer to exit.
    if (shutdownFlag_ && queue_.empty()) {
        return false;
    }

    frame = std::move(queue_.front());
    queue_.pop();
    return true;
}

void FrameQueue::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        shutdownFlag_ = true;
    }
    // Wake up ALL waiting consumers so they can observe the shutdown flag.
    condVar_.notify_all();
}

size_t FrameQueue::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
}

bool FrameQueue::isShutdown() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return shutdownFlag_;
}
