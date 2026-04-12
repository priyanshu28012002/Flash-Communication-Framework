#include <commframe.hpp>
#include <iostream>
#include <thread>
#include <chrono>
#include <cstring>
#include <cmath>
#include <random>
#include <atomic>
#include <csignal>
#include <iomanip> // Required for std::setprecision and std::fixed


// Data structures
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
    
    void set_timestamp() {
        timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count();
    }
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
    
    void set_timestamp() {
        timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count();
    }
};




// Topic IDs
static constexpr commframe::TopicId TOPIC_IMU_DATA = 300;
static constexpr commframe::TopicId TOPIC_LIDAR_DATA = 200;

static std::atomic<bool> g_running{true};

// Serialization functions
std::vector<uint8_t> serialize_imu_data(const IMUData& data) {
    std::vector<uint8_t> buffer(sizeof(IMUData));
    std::memcpy(buffer.data(), &data, sizeof(IMUData));
    return buffer;
}

std::vector<uint8_t> serialize_lidar_frame(const LidarFrame& frame) {
    size_t total_size = sizeof(int64_t) + sizeof(uint32_t) + sizeof(uint32_t) + sizeof(bool);
    total_size += frame.points.size() * sizeof(LidarPoint);
    
    std::vector<uint8_t> buffer(total_size);
    size_t offset = 0;
    
    std::memcpy(buffer.data() + offset, &frame.timestamp_ns, sizeof(int64_t));
    offset += sizeof(int64_t);
    
    uint32_t num_points = frame.points.size();
    std::memcpy(buffer.data() + offset, &num_points, sizeof(uint32_t));
    offset += sizeof(uint32_t);
    
    std::memcpy(buffer.data() + offset, frame.points.data(), num_points * sizeof(LidarPoint));
    offset += num_points * sizeof(LidarPoint);
    
    std::memcpy(buffer.data() + offset, &frame.width, sizeof(uint32_t));
    offset += sizeof(uint32_t);
    std::memcpy(buffer.data() + offset, &frame.height, sizeof(uint32_t));
    offset += sizeof(uint32_t);
    std::memcpy(buffer.data() + offset, &frame.isDense, sizeof(bool));
    
    return buffer;
}

void signal_handler(int) {
    std::cout << "\n[Producer] Shutting down...\n";
    g_running = false;
}

int main() {
    std::signal(SIGINT, signal_handler);
    
    // ============================================================
    // 1. Setup IMU Channel (Shared Memory 1)
    // ============================================================
    commframe::MmapConfig imu_cfg;
    imu_cfg.shm_name   = "/commframe_imu";      // IMU channel
    imu_cfg.shm_size   = 5 * 1024 * 1024;       // 5MB
    imu_cfg.slot_count = 128;
    imu_cfg.is_creator = true;
    
    commframe::Node imu_node(2, "imu_producer");
    imu_node.add_transport(std::make_shared<commframe::MmapTransport>(imu_cfg));
    
    // ============================================================
    // 2. Setup LiDAR Channel (Shared Memory 2)
    // ============================================================
    commframe::MmapConfig lidar_cfg;
    lidar_cfg.shm_name   = "/commframe_lidar";   // LiDAR channel
    lidar_cfg.shm_size   = 50 * 1024 * 1024;     // 50MB for point clouds
    lidar_cfg.slot_count = 256;
    lidar_cfg.is_creator = true;
    
    commframe::Node lidar_node(3, "lidar_producer");
    lidar_node.add_transport(std::make_shared<commframe::MmapTransport>(lidar_cfg));
    
    // Start both nodes
    if (imu_node.start() != commframe::Error::OK) {
        std::cerr << "Failed to start IMU channel\n";
        return 1;
    }
    std::cout << "[IMU Channel] Created: " << imu_cfg.shm_name << "\n";
    
    if (lidar_node.start() != commframe::Error::OK) {
        std::cerr << "Failed to start LiDAR channel\n";
        return 1;
    }
    std::cout << "[LiDAR Channel] Created: " << lidar_cfg.shm_name << "\n";
    
    std::cout << "\n=== Sensor Fusion Producer Started ===\n"
              << "Publishing IMU at 100 Hz\n"
              << "Publishing LiDAR at 10 Hz\n"
              << "Press Ctrl+C to stop\n\n";
    
    // Random generator for LiDAR simulation
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_real_distribution<> dis(-10.0, 10.0);
    std::uniform_real_distribution<> intensity_dis(0.0, 100.0);
    
    // Timing variables
    auto last_imu_time = std::chrono::steady_clock::now();
    auto last_lidar_time = std::chrono::steady_clock::now();
    const auto imu_interval = std::chrono::milliseconds(10);   // 100 Hz
    const auto lidar_interval = std::chrono::milliseconds(100); // 10 Hz
    
    int imu_sequence = 0;
    int lidar_sequence = 0;
    double imu_time = 0.0;
    
    // Main production loop
    while (g_running) {
        auto now = std::chrono::steady_clock::now();
        
        // ============================================================
        // Produce IMU Data (High frequency - 100 Hz)
        // ============================================================
        if (now - last_imu_time >= imu_interval) {
            IMUData imu;
            imu.set_timestamp();
            
            // Simulate IMU data with realistic motion patterns
            imu.accel.x = sin(imu_time) * 0.1;
            imu.accel.y = cos(imu_time * 1.2) * 0.1;
            imu.accel.z = 9.81 + sin(imu_time * 2.0) * 0.05;
            
            imu.gyro.x = cos(imu_time) * 0.05;
            imu.gyro.y = sin(imu_time * 1.5) * 0.05;
            imu.gyro.z = sin(imu_time * 2.0) * 0.03;
            
            imu.mag.x = 30.0 + sin(imu_time * 0.5) * 2.0;
            imu.mag.y = 10.0 + cos(imu_time * 0.7) * 1.0;
            imu.mag.z = 50.0 + sin(imu_time * 0.3) * 3.0;
            
            imu.orientation.roll = sin(imu_time) * 0.1;
            imu.orientation.pitch = cos(imu_time * 1.2) * 0.1;
            imu.orientation.yaw = imu_time * 0.1;
            
            imu.temperature = 25.0 + sin(imu_time * 0.1) * 2.0;
            
            // Serialize and send IMU data
            auto imu_buffer = serialize_imu_data(imu);
            imu_node.publish(TOPIC_IMU_DATA, 
                             reinterpret_cast<const char*>(imu_buffer.data()), 
                             imu_buffer.size(),
                             0,
                             commframe::Priority::HIGH,
                             commframe::TransportKind::MMAP);
            
            std::cout << "[IMU #" << imu_sequence++ << "] "
                      << "accel=(" << std::fixed << std::setprecision(2) 
                      << imu.accel.x << "," << imu.accel.y << "," << imu.accel.z << ") "
                      << "temp=" << imu.temperature << "°C\n";
            
            last_imu_time = now;
            imu_time += 0.01;
        }
        
        // ============================================================
        // Produce LiDAR Data (Lower frequency - 10 Hz)
        // ============================================================
        if (now - last_lidar_time >= lidar_interval) {
            LidarFrame lidar;
            lidar.set_timestamp();
            lidar.width = 64;
            lidar.height = 32;
            lidar.isDense = true;
            
            // Generate simulated point cloud
            int num_points = 2048;
            lidar.points.reserve(num_points);
            
            for (int i = 0; i < num_points; ++i) {
                LidarPoint point;
                float angle = lidar_sequence * 0.1 + i * 0.01;
                
                // Simulate a 3D scene: ground plane + obstacles
                if (i < 1000) {
                    // Ground points
                    point.x = dis(gen);
                    point.y = dis(gen);
                    point.z = -0.5 + sin(angle) * 0.1;
                    point.intensity = 30.0 + intensity_dis(gen) * 0.3;
                } else {
                    // Obstacle points (simulate a wall)
                    point.x = 5.0 + sin(angle) * 2.0;
                    point.y = 3.0 + cos(angle) * 2.0;
                    point.z = sin(angle * 2.0) * 1.0;
                    point.intensity = 80.0 + intensity_dis(gen) * 0.2;
                }
                
                point.timeOffset = i * 0.001;
                lidar.points.push_back(point);
            }
            
            // Serialize and send LiDAR data
            auto lidar_buffer = serialize_lidar_frame(lidar);
            lidar_node.publish(TOPIC_LIDAR_DATA, 
                               reinterpret_cast<const char*>(lidar_buffer.data()), 
                               lidar_buffer.size(),
                               0,
                               commframe::Priority::NORMAL,
                               commframe::TransportKind::MMAP);
            
            std::cout << "[LIDAR #" << lidar_sequence++ << "] "
                      << "points=" << lidar.points.size() 
                      << " dims=" << lidar.width << "x" << lidar.height << "\n";
            
            last_lidar_time = now;
        }
        
        // Small sleep to prevent CPU hogging
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    
    // Cleanup
    std::cout << "\nCleaning up...\n";
    imu_node.stop();
    lidar_node.stop();
    
    // Clean shared memory (optional - uncomment if you want automatic cleanup)
    // std::this_thread::sleep_for(std::chrono::seconds(1));
    // system("rm -f /dev/shm/commframe_imu /dev/shm/commframe_lidar");
    
    std::cout << "Producer shutdown complete\n";
    return 0;
}