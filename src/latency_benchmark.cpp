#include "benchmark_framework.h"
#include "sync_adapter.h"
#include "loga_adapter.h"
#include "logb_adapter.h"
#include "logc_adapter.h"
#include "logd_adapter.h"
#include <iostream>
#include <vector>
#include <chrono>
#include <algorithm>
#include <numeric>

// 专门测试前端延时的函数
void test_frontend_latency(ILogger& logger, const std::string& test_name, int num_messages = 10000) {
    std::cout << "\n=== " << test_name << " Frontend Latency Test ===\n";
    
    logger.warmup();
    
    std::vector<uint64_t> latencies;
    latencies.reserve(num_messages);
    
    // 单线程测试前端延时
    for (int i = 0; i < num_messages; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        
        logger.log("Latency test message " + std::to_string(i));
        
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        latencies.push_back(duration);
    }
    
    // 等待处理完成
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    // 统计分析
    std::sort(latencies.begin(), latencies.end());
    
    uint64_t min_latency = latencies.front();
    uint64_t max_latency = latencies.back();
    uint64_t p50 = latencies[latencies.size() * 50 / 100];
    uint64_t p90 = latencies[latencies.size() * 90 / 100];
    uint64_t p95 = latencies[latencies.size() * 95 / 100];
    uint64_t p99 = latencies[latencies.size() * 99 / 100];
    uint64_t p999 = latencies[latencies.size() * 999 / 1000];
    
    double avg_latency = std::accumulate(latencies.begin(), latencies.end(), 0.0) / latencies.size();
    
    std::cout << "Frontend Latency Statistics:\n";
    std::cout << "  Min: " << min_latency << " ns\n";
    std::cout << "  Avg: " << std::fixed << std::setprecision(2) << avg_latency << " ns\n";
    std::cout << "  Max: " << max_latency << " ns\n";
    std::cout << "  P50: " << p50 << " ns\n";
    std::cout << "  P90: " << p90 << " ns\n";
    std::cout << "  P95: " << p95 << " ns\n";
    std::cout << "  P99: " << p99 << " ns\n";
    std::cout << "  P99.9: " << p999 << " ns\n";
    
    logger.print_stats();
    logger.shutdown();
}

int main() {
    std::cout << "=== Ultra Low Latency Logging Comparison ===\n";
    std::cout << "Testing frontend latency with single thread\n\n";
    
    // 测试同步日志器的前端延时
    {
        SyncAdapter sync_logger;
        test_frontend_latency(sync_logger, "Synchronous Logger");
    }
    
    // 测试LogA的前端延时
    {
        LogAAdapter loga_logger;
        test_frontend_latency(loga_logger, "LogA (Blocking Queue)");
    }
    
    // 测试LogB的前端延时
    {
        LogBAdapter logb_logger;
        test_frontend_latency(logb_logger, "LogB (Lock-Free Queue)");
    }
    
    // 测试LogC的前端延时
    {
        LogCAdapter logc_logger;
        test_frontend_latency(logc_logger, "LogC (Double Buffer)");
    }
    
    // 测试LogD的前端延时
    {
        LogDAdapter logd_logger;
        test_frontend_latency(logd_logger, "LogD (Ultra Low Latency)");
    }
    
    std::cout << "\n=== FRONTEND LATENCY COMPARISON SUMMARY ===\n";
    std::cout << "Lower latency is better for time-critical applications.\n";
    std::cout << "LogD is specifically optimized for minimal frontend latency.\n";
    std::cout << "Check log files for output verification:\n";
    std::cout << "- benchmark_sync.log\n";
    std::cout << "- benchmark_loga.log\n";
    std::cout << "- benchmark_logb.log\n";
    std::cout << "- benchmark_logc.log\n";
    std::cout << "- benchmark_logd.log\n";
    
    return 0;
}