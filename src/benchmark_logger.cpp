#include "benchmark_framework.h"
#include "loga_adapter.h"
#include "logb_adapter.h"
#include "logc_adapter.h"
#include "logd_adapter.h"
#include "loge_adapter.h"
#include "logf_adapter.h"
#include "sync_logger.h"
#include <memory>

int main() {
    BenchmarkFramework framework;
    
    // // 测试同步日志器（作为基准对比）
    // {
    //     auto logger = std::make_unique<SyncLogger>();
    //     logger->initialize("benchmark_sync.log");
        
    //     // 8线程测试
    //     framework.benchmark_multi_thread(*logger, 8, 6250);
    //     std::this_thread::sleep_for(std::chrono::milliseconds(100));
        
    //     logger->shutdown();
    //     logger.reset();
    //     std::this_thread::sleep_for(std::chrono::milliseconds(200));
    // }
    
    // // 测试LogA异步日志器
    // {
    //     auto logger = std::make_unique<LogAAdapter>();
    //     logger->initialize("benchmark_loga.log");
        
    //     // 8线程测试
    //     framework.benchmark_multi_thread(*logger, 8, 125000);
    //     std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
    //     logger->shutdown();
    //     logger.reset();
        
    //     // 等待异步日志系统完全关闭
    //     std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    // }
    
    // // 测试LogB无锁日志器
    // {
    //     auto logger = std::make_unique<LogBAdapter>();
    //     logger->initialize("benchmark_logb.log");
        
    //     // 8线程测试
    //     framework.benchmark_multi_thread(*logger, 8, 125000);
    //     std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
    //     logger->shutdown();
    //     logger.reset();
        
    //     // 等待无锁系统完全关闭
    //     std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    // }
    
    // // 测试LogC双缓冲区日志器
    // {
    //     auto logger = std::make_unique<LogCAdapter>();
    //     logger->initialize("benchmark_logc.log");
        
    //     // 8线程测试
    //     framework.benchmark_multi_thread(*logger, 8, 125000);
    //     std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
    //     logger->shutdown();
    //     logger.reset();
        
    //     // 等待双缓冲区系统完全关闭
    //     std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    // }

    // // 测试LogD（超低延时日志器）
    // {
    //     auto logger = std::make_unique<LogDAdapter>();
    //     logger->initialize("benchmark_logd.log");
        
    //     framework.benchmark_multi_thread(*logger, 8, 125000);
    //     std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
    //     logger->shutdown();
        
    //     // 等待LogD完全处理完成
    //     std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    // }

    // 测试LogE（mmap双缓冲区日志器）
    {
        auto logger = std::make_unique<LogEAdapter>();
        logger->initialize("benchmark_loge.log");
        
        framework.benchmark_multi_thread(*logger, 8, 12500*4);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
        logger->shutdown();
        
        // 等待LogE完全处理完成
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }

    // 测试LogF（终极牛逼日志库）
    {
        auto logger = std::make_unique<LogFAdapter>();
        logger->initialize("benchmark_logf.log");
        
        framework.benchmark_multi_thread(*logger, 8, 125000);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
        logger->shutdown();
        
        // 等待LogF完全处理完成
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }
    
    // 打印详细结果和比较
    framework.print_summary();
    
    return 0;
}