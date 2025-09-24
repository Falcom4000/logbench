#ifndef LOGE_ADAPTER_H
#define LOGE_ADAPTER_H

#include "benchmark_framework.h"
#include "logE.h"
#include <chrono>
#include <iomanip>
#include <iostream>
#include <thread>

class LogEAdapter : public ILogger {
private:
    LogE::Logger logger_;
    bool initialized_ = false;
    
public:
    LogEAdapter() : logger_(LogE::LogLevel::DEBUG, 3276800) {
    }

    ~LogEAdapter() override {
        if (initialized_) {
            shutdown();
        }
    }

    // 禁止拷贝和移动
    LogEAdapter(const LogEAdapter&) = delete;
    LogEAdapter& operator=(const LogEAdapter&) = delete;
    LogEAdapter(LogEAdapter&&) = delete;
    LogEAdapter& operator=(LogEAdapter&&) = delete;

    void log_info(const std::string& message) override {
        logger_.info(__FILE__, __LINE__, message);
    }

    void initialize(const std::string& log_file) override {
        logger_.set_log_file(log_file);
        initialized_ = true;
        
        // 预热：发送一些消息让mmap系统稳定
        for (int i = 0; i < 1000; ++i) {
            logger_.info(__FILE__, __LINE__, "warmup message " + std::to_string(i));
        }
        
        // 短暂等待确保预热消息被处理
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    void shutdown() override {
        // LogE的析构函数会自动处理shutdown
        initialized_ = false;
    }

    std::string get_name() const override {
        return "LogE (Mmap Double Buffer)";
    }

    // 实现统计接口
    uint64_t get_messages_processed() const override {
        return logger_.get_messages_processed();
    }
    
    uint64_t get_messages_dropped() const override {
        return logger_.get_messages_dropped();
    }

    void print_stats() const {
        std::cout << "LogE Performance Stats:\n";
        std::cout << "  Messages Processed: " << logger_.get_messages_processed() << "\n";
        std::cout << "  Messages Dropped: " << logger_.get_messages_dropped() << "\n";
        std::cout << "  Write Failures: " << logger_.get_write_failures() << "\n";
        std::cout << "  Total Writes: " << logger_.get_total_writes() << "\n";
        std::cout << "  Total Reads: " << logger_.get_total_reads() << "\n";
        std::cout << "  Buffer Swaps: " << logger_.get_swap_count() << "\n";
        std::cout << "  Write Buffer Usage: " << logger_.get_write_buffer_usage() << "\n";
        std::cout << "  Read Buffer Usage: " << logger_.get_read_buffer_usage() << "\n";
    }
};

#endif // LOGE_ADAPTER_H