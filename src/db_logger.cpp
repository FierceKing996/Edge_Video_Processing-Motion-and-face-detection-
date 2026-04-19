// ============================================================================
// db_logger.cpp — MongoDB Analytics Event Logger Implementation
// ============================================================================

#include "db_logger.h"
#include <iostream>
#include <chrono>
#include <mongocxx/uri.hpp>
#include <mongocxx/exception/exception.hpp>
#include <bsoncxx/builder/basic/document.hpp>
#include <bsoncxx/builder/basic/array.hpp>
#include <bsoncxx/builder/basic/kvp.hpp>
#include <bsoncxx/types.hpp>

using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;
using bsoncxx::builder::basic::make_array;

// ============================================================================
// Construction / Destruction
// ============================================================================

DbLogger::DbLogger(const std::string& uri,
                   const std::string& dbName,
                   const std::string& collectionName)
    : uri_(uri), dbName_(dbName), collectionName_(collectionName) {
}

DbLogger::~DbLogger() {
    close();
}

// ============================================================================
// Connection Management
// ============================================================================

bool DbLogger::connect() {
    try {
        client_ = std::make_unique<mongocxx::client>(mongocxx::uri{uri_});

        // Verify the connection by pinging the server
        auto admin = (*client_)["admin"];
        auto pingCmd = make_document(kvp("ping", 1));
        admin.run_command(pingCmd.view());

        // Get handles to the target database and collection
        db_         = (*client_)[dbName_];
        collection_ = db_[collectionName_];
        connected_  = true;

        std::cout << "[DB] Connected to MongoDB at " << uri_ << std::endl;
        std::cout << "[DB] Database: " << dbName_
                  << ", Collection: " << collectionName_ << std::endl;
        return true;
    } catch (const mongocxx::exception& e) {
        std::cerr << "[DB] MongoDB connection error: " << e.what() << std::endl;
        connected_ = false;
        return false;
    } catch (const std::exception& e) {
        std::cerr << "[DB] Unexpected connection error: " << e.what() << std::endl;
        connected_ = false;
        return false;
    }
}

void DbLogger::close() {
    if (connected_) {
        client_.reset();
        connected_ = false;
        std::cout << "[DB] MongoDB connection closed" << std::endl;
    }
}

// ============================================================================
// Event Logging
// ============================================================================
//
// Inserts a BSON document with the following structure:
//   {
//       "timestamp":    "2026-04-19T16:00:00.123Z",
//       "type":         "face",
//       "object_count": 2,
//       "confidence":   0.85,
//       "rois":         [ { "x": 10, "y": 20, "width": 50, "height": 50 }, ... ],
//       "created_at":   ISODate("...")
//   }
//
// The method is resilient: on failure, it logs a warning but never throws.
// This ensures the video pipeline is never blocked by database issues.
//
// ============================================================================

void DbLogger::logEvent(const DetectionResult& result) {
    if (!connected_) {
        return;   // Silently skip if not connected
    }

    try {
        // Build the ROIs array
        auto roisArray = bsoncxx::builder::basic::array{};
        for (const auto& roi : result.rois) {
            roisArray.append(make_document(
                kvp("x", roi.x),
                kvp("y", roi.y),
                kvp("width", roi.width),
                kvp("height", roi.height)
            ));
        }

        // Build the event document
        auto doc = make_document(
            kvp("timestamp",    result.timestamp),
            kvp("type",         result.type),
            kvp("object_count", result.objectCount),
            kvp("confidence",   result.confidence),
            kvp("rois",         roisArray.view()),
            kvp("created_at",   bsoncxx::types::b_date{
                std::chrono::system_clock::now()
            })
        );

        // Insert into the collection
        collection_.insert_one(doc.view());

    } catch (const mongocxx::exception& e) {
        std::cerr << "[DB] Insert failed: " << e.what() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "[DB] Unexpected error logging event: " << e.what() << std::endl;
    }
}
