// ============================================================================
// db_logger.h — MongoDB Analytics Event Logger
// ============================================================================
//
// Logs DetectionResult events to a MongoDB collection as BSON documents.
//
// Document schema:
//   {
//       "timestamp":    "<ISO 8601>",
//       "type":         "face" | "motion",
//       "object_count": <int>,
//       "confidence":   <double>,
//       "rois":         [ { "x": .., "y": .., "width": .., "height": .. }, ... ],
//       "created_at":   ISODate("...")
//   }
//
// The logger is resilient: if the connection fails, events are silently
// skipped and a warning is printed.  This ensures the video pipeline
// never blocks on database issues.
//
// ============================================================================
#pragma once

#include <string>
#include <memory>
#include <mongocxx/client.hpp>
#include <mongocxx/database.hpp>
#include <mongocxx/collection.hpp>
#include "analytics_engine.h"   // for DetectionResult

class DbLogger {
public:
    /// Construct the logger (does NOT connect yet).
    DbLogger(const std::string& uri,
             const std::string& dbName,
             const std::string& collectionName);
    ~DbLogger();

    // Non-copyable
    DbLogger(const DbLogger&) = delete;
    DbLogger& operator=(const DbLogger&) = delete;

    /// Establish connection to MongoDB.
    /// @return true on success.
    bool connect();

    /// Insert a detection event document.
    /// Silently fails if not connected (logs a warning).
    void logEvent(const DetectionResult& result);

    /// Close the connection.
    void close();

    /// Whether we have an active connection.
    bool isConnected() const { return connected_; }

private:
    std::string uri_;
    std::string dbName_;
    std::string collectionName_;

    std::unique_ptr<mongocxx::client>     client_;
    mongocxx::database                    db_;
    mongocxx::collection                  collection_;
    bool                                  connected_ = false;
};
