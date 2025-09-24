#include "src/logF.h"
#include <iostream>
#include <chrono>
#include <thread>
#include <vector>

int main() {
    try {
        // 初始化LogF
        LogF::LoggerManager::initialize("performance_test.log");
        auto& logger = LogF::LoggerManager::get_instance();
        
        std::cout << "Starting LogF high throughput test...\n";
        
        // ================= 高吞吐量测试 =================
        const int ht_threads = 8;
        const int ht_messages_per_thread = 1250000;
        const int ht_total_messages = ht_threads * ht_messages_per_thread;
        
        std::vector<std::thread> ht_threads_vec;
        ht_threads_vec.reserve(ht_threads);
        
        auto ht_start = std::chrono::high_resolution_clock::now();
        
        for (int t = 0; t < ht_threads; ++t) {
            ht_threads_vec.emplace_back([&logger, ht_messages_per_thread, t]() {
                for (int i = 0; i < ht_messages_per_thread; ++i) {
                    logger.info("Throughput Thread % message % with value %", t, i, 3);
                }
            });
        }
        
        for (auto& thread : ht_threads_vec) {
            thread.join();
        }
        
        logger.flush();
        auto ht_end = std::chrono::high_resolution_clock::now();
        auto ht_duration = std::chrono::duration_cast<std::chrono::microseconds>(ht_end - ht_start);
        
        std::cout << "High Throughput Test Results:\n";
        std::cout << "  Threads: " << ht_threads << "\n";
        std::cout << "  Messages per thread: " << ht_messages_per_thread << "\n";
        std::cout << "  Total messages: " << ht_total_messages << "\n";
        std::cout << "  Time: " << ht_duration.count() << " μs\n";
        std::cout << "  Throughput: " << (ht_total_messages * 1000000.0 / ht_duration.count()) << " msg/sec\n";
        std::cout << "  Messages processed: " << logger.get_messages_processed() << "\n";
        std::cout << "  Messages dropped: " << logger.get_messages_dropped() << "\n";
        
        double ht_drop_rate = 0.0;
        if (ht_total_messages > 0) {
            ht_drop_rate = (logger.get_messages_dropped() * 100.0) / ht_total_messages;
        }
        std::cout << "  Drop rate: " << ht_drop_rate << "%\n";
        
        // ================= RDTSC性能测量 =================
        std::cout << "\n=== RDTSC Performance Measurement ===\n";
        std::cout << "  Total log calls: " << logger.get_total_log_calls() << "\n";
        std::cout << "  Average cycles per log: " << logger.get_average_cycles_per_log() << " cycles\n";
        // 打印双重延时统计
        logger.print_latency_stats();
        
        // 关闭
        LogF::LoggerManager::shutdown();
        
        std::cout << "\n=== LogF Performance Test Summary ===\n";
        std::cout << "✓ High throughput: " << (ht_total_messages * 1000000.0 / ht_duration.count()) << " msg/sec\n";
        std::cout << "✓ Drop rate: " << ht_drop_rate << "%\n";
        std::cout << "Test completed successfully!\n";
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    
    return 0;
}