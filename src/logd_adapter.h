#ifndef LOGD_ADAPTER_H
#define LOGD_ADAPTER_H

#include "logD.h"
#include "benchmark_framework.h"
#include <iostream>
#include <iomanip>

class LogDAdapter : public ILogger {
private:
    LogD::Logger logger_;

public:
    LogDAdapter() : logger_(LogD::LogLevel::DEBUG, 3276800 * 2) {
    }

    ~LogDAdapter() override = default;

    // 禁止拷贝和移动
    LogDAdapter(const LogDAdapter&) = delete;
    LogDAdapter& operator=(const LogDAdapter&) = delete;
    LogDAdapter(LogDAdapter&&) = delete;
    LogDAdapter& operator=(LogDAdapter&&) = delete;

    void log_info(const std::string& message) override {
        logger_.info(__FILE__, __LINE__, message);
    }

    void initialize(const std::string& log_file) override {
        logger_.set_log_file(log_file);
        
        // 预热：发送一些消息让系统稳定
        for (int i = 0; i < 1000; ++i) {
            logger_.info(__FILE__, __LINE__, "warmup message " + std::to_string(i));
        }
        
        // 短暂等待确保预热消息被处理
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    void shutdown() override {
        // LogD的析构函数会自动处理shutdown
    }

    std::string get_name() const override {
        return "LogD (Ultra Low Latency)";
    }

    // 实现统计接口
    uint64_t get_messages_processed() const override {
        return logger_.get_messages_processed();
    }
    
    uint64_t get_messages_dropped() const override {
        return logger_.get_messages_dropped();
    }

    void print_stats() const {
        std::cout << "LogD Performance Stats:\n";
        std::cout << "  Messages Processed: " << logger_.get_messages_processed() << "\n";
        std::cout << "  Messages Dropped: " << logger_.get_messages_dropped() << "\n";
        std::cout << "  Average Frontend Latency: " << std::fixed << std::setprecision(2) 
                  << logger_.get_average_frontend_latency_ns() << " ns\n";
        std::cout << "  Queue Size: " << logger_.get_queue_size() << "\n";
    }
};

#endif // LOGD_ADAPTER_H