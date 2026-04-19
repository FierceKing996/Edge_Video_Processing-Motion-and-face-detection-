# ============================================================================
# Edge Video Analytics Pipeline — CMake Build Configuration
# ============================================================================
cmake_minimum_required(VERSION 3.15)
project(EdgeVideoAnalytics LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ============================================================================
# Dependencies
# ============================================================================

# --- OpenCV ---
find_package(OpenCV REQUIRED COMPONENTS core imgproc objdetect highgui videoio video)
message(STATUS "OpenCV version: ${OpenCV_VERSION}")
message(STATUS "OpenCV libraries: ${OpenCV_LIBS}")

# --- GStreamer ---
# On Windows: Uses the official GStreamer SDK via environment variable
# On Linux:   Uses pkg-config
if(WIN32)
    # Look for GStreamer SDK installation
    if(DEFINED ENV{GSTREAMER_1_0_ROOT_MSVC_X86_64})
        set(GSTREAMER_ROOT "$ENV{GSTREAMER_1_0_ROOT_MSVC_X86_64}")
    elseif(EXISTS "C:/gstreamer/1.0/msvc_x86_64")
        set(GSTREAMER_ROOT "C:/gstreamer/1.0/msvc_x86_64")
    else()
        message(FATAL_ERROR
            "GStreamer SDK not found. Please install from:\n"
            "  https://gstreamer.freedesktop.org/download/\n"
            "Install both Runtime and Development (MSVC 64-bit).\n"
            "Then set GSTREAMER_1_0_ROOT_MSVC_X86_64 environment variable.")
    endif()

    message(STATUS "GStreamer root: ${GSTREAMER_ROOT}")

    set(GST_INCLUDE_DIRS
        "${GSTREAMER_ROOT}/include/gstreamer-1.0"
        "${GSTREAMER_ROOT}/include/glib-2.0"
        "${GSTREAMER_ROOT}/lib/glib-2.0/include"
    )
    set(GST_LIBRARY_DIR "${GSTREAMER_ROOT}/lib")

    # Find GStreamer libraries
    find_library(GST_LIB        gstreamer-1.0   PATHS ${GST_LIBRARY_DIR} REQUIRED)
    find_library(GST_APP_LIB    gstapp-1.0      PATHS ${GST_LIBRARY_DIR} REQUIRED)
    find_library(GST_VIDEO_LIB  gstvideo-1.0    PATHS ${GST_LIBRARY_DIR} REQUIRED)
    find_library(GOBJECT_LIB    gobject-2.0     PATHS ${GST_LIBRARY_DIR} REQUIRED)
    find_library(GLIB_LIB       glib-2.0        PATHS ${GST_LIBRARY_DIR} REQUIRED)

    set(GST_LIBRARIES ${GST_LIB} ${GST_APP_LIB} ${GST_VIDEO_LIB} ${GOBJECT_LIB} ${GLIB_LIB})
else()
    # Linux: use pkg-config
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0)
    pkg_check_modules(GST_APP REQUIRED IMPORTED_TARGET gstreamer-app-1.0)
    pkg_check_modules(GST_VIDEO REQUIRED IMPORTED_TARGET gstreamer-video-1.0)

    set(GST_INCLUDE_DIRS ${GST_INCLUDE_DIRS} ${GST_APP_INCLUDE_DIRS} ${GST_VIDEO_INCLUDE_DIRS})
    set(GST_LIBRARIES PkgConfig::GST PkgConfig::GST_APP PkgConfig::GST_VIDEO)
endif()

# --- MongoDB C++ Driver ---
find_package(mongocxx CONFIG REQUIRED)
find_package(bsoncxx CONFIG REQUIRED)
message(STATUS "MongoDB C++ driver found")

# --- nlohmann/json (fetched automatically) ---
include(FetchContent)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)
FetchContent_MakeAvailable(nlohmann_json)

# ============================================================================
# Download Haar Cascade (if not present)
# ============================================================================
set(HAAR_CASCADE_DIR "${CMAKE_SOURCE_DIR}/data")
set(HAAR_CASCADE_FILE "${HAAR_CASCADE_DIR}/haarcascade_frontalface_alt.xml")

if(NOT EXISTS ${HAAR_CASCADE_FILE})
    message(STATUS "Downloading Haar cascade classifier for face detection...")
    file(MAKE_DIRECTORY ${HAAR_CASCADE_DIR})
    file(DOWNLOAD
        "https://raw.githubusercontent.com/opencv/opencv/4.x/data/haarcascades/haarcascade_frontalface_alt.xml"
        ${HAAR_CASCADE_FILE}
        SHOW_PROGRESS
        STATUS DOWNLOAD_STATUS
    )
    list(GET DOWNLOAD_STATUS 0 STATUS_CODE)
    if(NOT STATUS_CODE EQUAL 0)
        message(WARNING "Failed to download Haar cascade. Please manually place haarcascade_frontalface_alt.xml in data/")
    else()
        message(STATUS "Haar cascade downloaded successfully")
    endif()
endif()

# ============================================================================
# Sources & Executable
# ============================================================================
set(SOURCES
    src/main.cpp
    src/config.cpp
    src/frame_queue.cpp
    src/gst_pipeline.cpp
    src/analytics_engine.cpp
    src/db_logger.cpp
)

add_executable(edge_analytics ${SOURCES})

target_include_directories(edge_analytics PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${OpenCV_INCLUDE_DIRS}
    ${GST_INCLUDE_DIRS}
)

target_link_libraries(edge_analytics PRIVATE
    ${OpenCV_LIBS}
    ${GST_LIBRARIES}
    mongo::mongocxx_shared
    mongo::bsoncxx_shared
    nlohmann_json::nlohmann_json
)

# Enable warnings
if(MSVC)
    target_compile_options(edge_analytics PRIVATE /W4)
else()
    target_compile_options(edge_analytics PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ============================================================================
# Copy data files to build directory
# ============================================================================
add_custom_command(TARGET edge_analytics POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/data"
        "$<TARGET_FILE_DIR:edge_analytics>/data"
    COMMENT "Copying data files to build directory"
)

# Copy config.json to build directory
add_custom_command(TARGET edge_analytics POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/config.json"
        "$<TARGET_FILE_DIR:edge_analytics>/config.json"
    COMMENT "Copying config.json to build directory"
)
