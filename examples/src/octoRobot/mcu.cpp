// #include <commframe.hpp>
// #include <iostream>
// #include <thread>
// #include <chrono>
// #include <atomic>
// #include <csignal>
// #include <cstring>
// #include "ndtData.hpp"

// static std::atomic<bool> g_running { true };
// static constexpr commframe::TopicId TOPIC_NDT_DATA = 1;

// // Deserialization helper
// NDTData deserialize_ndt_data(const std::string& payload) {
//     NDTData result;
//     if (payload.size() >= sizeof(NDTData)) {
//         std::memcpy(&result, payload.data(), sizeof(NDTData));
//     } else {
//         std::cerr << "Warning: Received incomplete NDT data. Expected " 
//                   << sizeof(NDTData) << " bytes, got " << payload.size() << "\n";
//     }
//     return result;
// }

// int main() {
//     std::signal(SIGINT, [](int){ g_running = false; });

//     commframe::MmapConfig cfg;
//     cfg.shm_name   = "/commframe_ndt";
//     cfg.shm_size   = 10 * 1024 * 1024;
//     cfg.slot_count = 128;
//     cfg.is_creator = false;   // Reader does NOT create

//     commframe::Node node(2, "ndt_reader");
//     node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));

//     if (node.start() != commframe::Error::OK) {
//         std::cerr << "Failed to start node (is the writer running?)\n";
//         return 1;
//     }

//     node.subscribe(TOPIC_NDT_DATA, [](const commframe::Message& m) {
//         std::string payload = m.payload_str();
        
//         if (payload.size() < sizeof(NDTData)) {
//             std::cerr << "Received incomplete data. Expected " 
//                       << sizeof(NDTData) << " bytes, got " << payload.size() << "\n";
//             return;
//         }
        
//         NDTData received = deserialize_ndt_data(payload);
        
//         auto timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
//             received.timestamp.time_since_epoch()).count();
        
//         std::cout << "\n[NDT Reader] Received NDT data:\n"
//                   << "  Timestamp: " << timestamp_ms << " ms\n"
//                   << "  Gain: [" << received.Gain[0] << ", " << received.Gain[1] << "]\n"
//                   << "  Gate 0: Start=" << received.Gates[0].Start 
//                   << ", Threshold=" << received.Gates[0].Threshold
//                   << ", End=" << received.Gates[0].End << "\n"
//                   << "  Gate 1: Start=" << received.Gates[1].Start 
//                   << ", Threshold=" << received.Gates[1].Threshold
//                   << ", End=" << received.Gates[1].End << "\n"
//                   << "  A-scan size: " << received.ascan.size() << " points\n"
//                   << "  A-scan[0..4]: ";
        
//         for (int i = 0; i < std::min(5, (int)received.ascan.size()); ++i) {
//             std::cout << received.ascan[i] << " ";
//         }
//         std::cout << "...\n";
//     });

//     std::cout << "[NDT Reader] listening for NDT data… (Ctrl-C to quit)\n";
    
//     while (g_running) {
//         std::this_thread::sleep_for(std::chrono::milliseconds(100));
//     }

//     node.stop();
//     return 0;
// }

#include <commframe.hpp>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <cstring>
#include <iomanip>
#include <vector>

// Data structures (copy from producer or include headers)
struct Vec3 {
    double x{0.0};
    double y{0.0};
    double z{0.0};
};

struct Orientation {
    double roll{0.0};
    double pitch{0.0};
    double yaw{0.0};
};

struct IMUData {
    int64_t timestamp_ns;
    Vec3 accel;
    Vec3 gyro;
    Vec3 mag;
    Orientation orientation;
    double temperature{0.0};
};

struct LidarPoint {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float intensity{0.0f};
    float timeOffset{0.0f};
};

struct LidarFrame {
    int64_t timestamp_ns;
    std::vector<LidarPoint> points;
    uint32_t width{0};
    uint32_t height{0};
    bool isDense{true};
};

// Topic IDs
static constexpr commframe::TopicId TOPIC_IMU_DATA = 300;
static constexpr commframe::TopicId TOPIC_LIDAR_DATA = 200;

static std::atomic<bool> g_running{true};

// Statistics
struct Stats {
    int imu_count{0};
    int lidar_count{0};
    std::chrono::steady_clock::time_point last_report;
} g_stats;

// Deserialization functions
IMUData deserialize_imu_data(const std::string& payload) {
    IMUData result;
    if (payload.size() >= sizeof(IMUData)) {
        std::memcpy(&result, payload.data(), sizeof(IMUData));
    }
    return result;
}

LidarFrame deserialize_lidar_frame(const std::string& payload) {
    LidarFrame result;
    size_t offset = 0;
    
    std::memcpy(&result.timestamp_ns, payload.data() + offset, sizeof(int64_t));
    offset += sizeof(int64_t);
    
    uint32_t num_points;
    std::memcpy(&num_points, payload.data() + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);
    
    result.points.resize(num_points);
    if (num_points > 0) {
        std::memcpy(result.points.data(), payload.data() + offset, num_points * sizeof(LidarPoint));
        offset += num_points * sizeof(LidarPoint);
    }
    
    std::memcpy(&result.width, payload.data() + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);
    std::memcpy(&result.height, payload.data() + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);
    std::memcpy(&result.isDense, payload.data() + offset, sizeof(bool));
    
    return result;
}

void print_stats() {
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - g_stats.last_report).count();
    
    if (elapsed >= 5) {
        std::cout << "\n=== MCU Statistics (last 5 seconds) ===\n"
                  << "IMU messages:   " << g_stats.imu_count << "\n"
                  << "LiDAR frames:   " << g_stats.lidar_count << "\n"
                  << "Total bandwidth: ~" 
                  << (g_stats.imu_count * sizeof(IMUData) + 
                      g_stats.lidar_count * 2048 * sizeof(LidarPoint)) / (1024 * elapsed) 
                  << " KB/s\n"
                  << "========================================\n\n";
        
        g_stats.imu_count = 0;
        g_stats.lidar_count = 0;
        g_stats.last_report = now;
    }
}

int main() {
    std::signal(SIGINT, [](int) { 
        std::cout << "\nShutting down MCU...\n"; 
        g_running = false; 
    });
    
    g_stats.last_report = std::chrono::steady_clock::now();
    
    // ============================================================
    // Connect to IMU Channel
    // ============================================================
    commframe::MmapConfig imu_cfg;
    imu_cfg.shm_name   = "/commframe_imu";
    imu_cfg.shm_size   = 5 * 1024 * 1024;
    imu_cfg.slot_count = 128;
    imu_cfg.is_creator = false;
    
    commframe::Node imu_node(12, "mcu_imu");
    imu_node.add_transport(std::make_shared<commframe::MmapTransport>(imu_cfg));
    
    // ============================================================
    // Connect to LiDAR Channel
    // ============================================================
    commframe::MmapConfig lidar_cfg;
    lidar_cfg.shm_name   = "/commframe_lidar";
    lidar_cfg.shm_size   = 50 * 1024 * 1024;
    lidar_cfg.slot_count = 256;
    lidar_cfg.is_creator = false;
    
    commframe::Node lidar_node(13, "mcu_lidar");
    lidar_node.add_transport(std::make_shared<commframe::MmapTransport>(lidar_cfg));
    
    // Start nodes
    if (imu_node.start() != commframe::Error::OK) {
        std::cerr << "Warning: Failed to connect to IMU channel\n";
    } else {
        std::cout << "Connected to IMU channel\n";
    }
    
    if (lidar_node.start() != commframe::Error::OK) {
        std::cerr << "Warning: Failed to connect to LiDAR channel\n";
    } else {
        std::cout << "Connected to LiDAR channel\n";
    }
    
    // ============================================================
    // Subscribe to IMU Data
    // ============================================================
    imu_node.subscribe(TOPIC_IMU_DATA, [](const commframe::Message& m) {
        std::string payload = m.payload_str();
        if (payload.size() >= sizeof(IMUData)) {
            IMUData data = deserialize_imu_data(payload);
            g_stats.imu_count++;
            
            std::cout << "\n[IMU] " << std::fixed << std::setprecision(2)
                      << "Accel=(" << data.accel.x << "," << data.accel.y << "," << data.accel.z << ") "
                      << "Gyro=(" << data.gyro.x << "," << data.gyro.y << "," << data.gyro.z << ") "
                      << "Temp=" << data.temperature << "°C\n";
        }
    });
    
    // ============================================================
    // Subscribe to LiDAR Data
    // ============================================================
    lidar_node.subscribe(TOPIC_LIDAR_DATA, [](const commframe::Message& m) {
        std::string payload = m.payload_str();
        if (payload.size() > sizeof(int64_t)) {
            LidarFrame frame = deserialize_lidar_frame(payload);
            g_stats.lidar_count++;
            
            // Calculate statistics
            float avg_intensity = 0.0;
            float min_z = 1000.0, max_z = -1000.0;
            for (const auto& p : frame.points) {
                avg_intensity += p.intensity;
                min_z = std::min(min_z, p.z);
                max_z = std::max(max_z, p.z);
            }
            avg_intensity /= frame.points.size();
            
            std::cout << "\n[LiDAR] " 
                      << "Points=" << frame.points.size() << " "
                      << "Dims=" << frame.width << "x" << frame.height << " "
                      << "Z range=[" << std::fixed << std::setprecision(2) 
                      << min_z << "," << max_z << "] "
                      << "Avg Intensity=" << (int)avg_intensity << "\n";
            
            // Show first few points
            if (frame.points.size() > 0) {
                std::cout << "  First point: (" 
                          << frame.points[0].x << ","
                          << frame.points[0].y << ","
                          << frame.points[0].z << ") "
                          << "intensity=" << frame.points[0].intensity << "\n";
            }
        }
    });
    
    std::cout << "\n=== MCU Receiver Started ===\n"
              << "Listening for IMU and LiDAR data...\n"
              << "Press Ctrl+C to quit\n\n";
    
    // Main loop
    while (g_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        print_stats();
    }
    
    // Cleanup
    imu_node.stop();
    lidar_node.stop();
    
    std::cout << "MCU shutdown complete\n";
    return 0;
}