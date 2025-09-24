#include "src/logF.h"
#include <iostream>
#include <iomanip>

int main() {
    try {
        std::cout << "Starting LogF RDTSC performance test...\n";
        
        // 初始化LogF
        LogF::LoggerManager::initialize("rdtsc_test.log");
        auto& logger = LogF::LoggerManager::get_instance();
        
        // 重置统计信息
        logger.reset_rdtsc_stats();
        
        std::cout << "Warming up with 1000 log calls...\n";
        // 预热：记录1000条消息
        for (int i = 0; i < 1000; ++i) {
            logger.info("Warmup message % with value %", i, 3.14159);
        }
        
        // 重置统计信息，开始正式测量
        logger.reset_rdtsc_stats();
        
        std::cout << "Measuring performance with 10000 log calls...\n";
        // 正式测量：记录10000条消息
        for (int i = 0; i < 10000; ++i) {
            logger.info("Performance test message % with data % and value %", i, "test_string", 2);
        }
        
        // 等待所有消息处理完成
        std::cout << "Flushing and collecting statistics...\n";
        logger.flush();
        
        // 输出RDTSC统计信息
        std::cout << "\n=== RDTSC Performance Statistics ===\n";
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "Total log calls: " << logger.get_total_log_calls() << "\n";
        std::cout << "Average cycles per log: " << logger.get_average_cycles_per_log() << " cycles\n";
        std::cout << "Minimum cycles per log: " << logger.get_min_cycles_per_log() << " cycles\n";
        std::cout << "Maximum cycles per log: " << logger.get_max_cycles_per_log() << " cycles\n";
        
        // 假设CPU频率为3GHz来估算时间
        double avg_cycles = logger.get_average_cycles_per_log();
        double estimated_ns_3ghz = (avg_cycles / 3.0);  // 3GHz = 3 cycles per ns
        std::cout << "Estimated time per log (assuming 3GHz CPU): " << estimated_ns_3ghz << " ns\n";
        
        // 输出其他统计信息
        std::cout << "\n=== General Statistics ===\n";
        std::cout << "Messages processed: " << logger.get_messages_processed() << "\n";
        std::cout << "Messages dropped: " << logger.get_messages_dropped() << "\n";
        
        double drop_rate = 0.0;
        uint64_t total_calls = logger.get_total_log_calls();
        if (total_calls > 0) {
            drop_rate = (logger.get_messages_dropped() * 100.0) / total_calls;
        }
        std::cout << "Drop rate: " << drop_rate << "%\n";
        
        // 关闭
        LogF::LoggerManager::shutdown();
        
        std::cout << "\nRDTSC performance test completed successfully!\n";
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    
    return 0;
}