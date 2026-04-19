# Edge Video Analytics Pipeline

A high-performance C++ application for real-time video analytics. It ingests a live video feed (RTSP camera, webcam, or test pattern), processes frames using OpenCV for face/motion detection, and logs analytics events to MongoDB — all without dropping frames.

## Architecture

```
┌───────────────┐     ┌───────────────┐     ┌───────────────────────┐
│  Video Source  │     │  Thread-Safe  │     │  Consumer Thread      │
│  (GStreamer)   ├────►│  FrameQueue   ├────►│  (std::thread)        │
│               │     │  (Bounded)    │     │                       │
│  • RTSP       │     │  max=5 frames │     │  ┌─────────────────┐  │
│  • Webcam     │     │               │     │  │ OpenCV Detection │  │
│  • Test       │     │  Drops oldest │     │  │ (Face / Motion)  │  │
│               │     │  when full    │     │  └────────┬────────┘  │
└───────────────┘     └───────────────┘     │           │           │
                                            │  ┌────────▼────────┐  │
  Producer: GStreamer                        │  │ MongoDB Logger   │  │
  streaming thread                          │  │ (event insert)   │  │
  pushes frames via                         │  └────────┬────────┘  │
  appsink callback                          │           │           │
                                            │  ┌────────▼────────┐  │
                                            │  │ Live Preview     │  │
                                            │  │ (cv::imshow)     │  │
                                            │  └─────────────────┘  │
                                            └───────────────────────┘
```

### Key Design Decisions

| Decision | Rationale |
|----------|-----------|
| **Bounded queue (max 5)** | Prevents unbounded memory growth during slow detection |
| **Oldest-frame-drop** | Consumer always processes the freshest frame |
| **`sync=false` on appsink** | Lowest latency — no clock synchronization |
| **Resilient DB logging** | MongoDB failure never blocks or crashes the pipeline |
| **Prepared BSON documents** | Efficient inserts for high-throughput logging |

---

## Prerequisites

### Windows

#### 1. Visual Studio 2022
- Install with the **"Desktop development with C++"** workload.

#### 2. CMake
- Download from [cmake.org](https://cmake.org/download/) (3.15+).
- Or install via: `winget install Kitware.CMake`

#### 3. vcpkg (C++ Package Manager)
```powershell
cd C:\
git clone https://github.com/microsoft/vcpkg.git
cd vcpkg
.\bootstrap-vcpkg.bat
.\vcpkg integrate install
```

#### 4. Install C++ Dependencies
```powershell
cd C:\vcpkg
.\vcpkg install opencv4:x64-windows
.\vcpkg install mongo-cxx-driver:x64-windows
```
> **Note:** This may take 15–30 minutes on first run.

#### 5. GStreamer SDK
1. Download from [gstreamer.freedesktop.org](https://gstreamer.freedesktop.org/download/)
2. Install **both** MSVC 64-bit packages:
   - `gstreamer-1.0-msvc-x86_64-*.msi` (Runtime)
   - `gstreamer-1.0-devel-msvc-x86_64-*.msi` (Development)
3. Default install path: `C:\gstreamer\1.0\msvc_x86_64`
4. The installer sets `GSTREAMER_1_0_ROOT_MSVC_X86_64` automatically.

#### 6. MongoDB
1. Download [MongoDB Community Server](https://www.mongodb.com/try/download/community)
2. Install and ensure `mongod` runs as a Windows service (default).
3. Default connection: `mongodb://localhost:27017`

### Linux (Ubuntu/Debian)

```bash
sudo apt update
sudo apt install -y \
    build-essential cmake pkg-config \
    libopencv-dev \
    libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
    gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-libav \
    libmongocxx-dev libbsoncxx-dev
```

---

## Building

### Windows (Visual Studio)
```powershell
cd "c:\Users\adity\Documents\edge video processing"

cmake -B build -G "Visual Studio 17 2022" -A x64 `
    -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake

cmake --build build --config Release
```

### Linux
```bash
cmake -B build
cmake --build build -j$(nproc)
```

The build system automatically:
- Downloads `nlohmann/json` via FetchContent
- Downloads the Haar cascade XML if not present in `data/`

---

## Configuration

Edit `config.json` (or pass a path as a CLI argument):

```json
{
    "rtsp_url": "rtsp://admin:password@192.168.1.100:554/stream",
    "use_test_source": false,
    "use_webcam": true,
    "detection_mode": "face",
    "display_output": true,
    "queue_max_size": 5,
    "motion": {
        "threshold": 5000,
        "learning_rate": 0.01
    },
    "face": {
        "cascade_path": "data/haarcascade_frontalface_alt.xml",
        "scale_factor": 1.1,
        "min_neighbors": 5,
        "min_face_size": 30
    },
    "mongodb": {
        "uri": "mongodb://localhost:27017",
        "database": "edge_analytics",
        "collection": "events"
    }
}
```

### Video Source Priority
| Setting | Source |
|---------|--------|
| `use_test_source: true` | Synthetic bouncing ball (no hardware needed) |
| `use_webcam: true` | Laptop/USB webcam (default) |
| Both `false` | RTSP IP camera via `rtsp_url` |

### Detection Modes
| Mode | Algorithm | Use Case |
|------|-----------|----------|
| `"face"` | Haar cascade (frontal face) | Attendance, access control |
| `"motion"` | MOG2 background subtraction | Surveillance, intrusion detection |

---

## Running

```bash
# From the build directory:
./edge_analytics                    # Uses config.json in current dir
./edge_analytics path/to/config.json  # Custom config path
```

### Controls
- **`q`** or **`ESC`** — Quit from the preview window
- **`Ctrl+C`** — Graceful shutdown from terminal

### Live Preview HUD
The preview window displays:
- **FPS** counter (green)
- **Events Logged** count (orange)
- **Queue** utilization (gray)
- **Bounding boxes** around detected faces (green) or motion regions (red)
- **Status bar** at the bottom with detection count

---

## MongoDB Schema

Events are stored in the `edge_analytics.events` collection:

```json
{
    "_id": ObjectId("..."),
    "timestamp": "2026-04-19T10:30:00.123Z",
    "type": "face",
    "object_count": 2,
    "confidence": 1.0,
    "rois": [
        { "x": 120, "y": 80, "width": 50, "height": 55 },
        { "x": 300, "y": 95, "width": 48, "height": 52 }
    ],
    "created_at": ISODate("2026-04-19T10:30:00.150Z")
}
```

### Querying Events
```javascript
// mongo shell
use edge_analytics

// Recent events
db.events.find().sort({ timestamp: -1 }).limit(10).pretty()

// Count by type
db.events.aggregate([
    { $group: { _id: "$type", count: { $sum: 1 } } }
])

// Events in the last hour
db.events.find({
    created_at: { $gte: new Date(Date.now() - 3600000) }
}).count()
```

---

## Project Structure

```
├── CMakeLists.txt              # Build configuration (GStreamer, OpenCV, MongoDB)
├── config.json                 # Runtime configuration
├── README.md                   # This file
├── include/
│   ├── config.h                # Configuration data structures
│   ├── frame_queue.h           # Thread-safe bounded queue
│   ├── gst_pipeline.h          # GStreamer pipeline wrapper
│   ├── analytics_engine.h      # Detection engine interface
│   └── db_logger.h             # MongoDB event logger
├── src/
│   ├── main.cpp                # Entry point & orchestration
│   ├── config.cpp              # JSON config parser
│   ├── frame_queue.cpp         # Producer-consumer queue
│   ├── gst_pipeline.cpp        # GStreamer lifecycle & appsink callback
│   ├── analytics_engine.cpp    # Face & motion detection algorithms
│   └── db_logger.cpp           # MongoDB BSON document insertion
└── data/
    └── haarcascade_frontalface_alt.xml  # Pre-trained face cascade (auto-downloaded)
```

---

## License

MIT
