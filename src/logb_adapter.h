#ifndef LOGB_ADAPTER_H
#define LOGB_ADAPTER_H

#include "benchmark_framework.h"
#include "logB.h"
#include <thread>
#include <chrono>

class LogBAdapter : public ILogger {
private:
    bool initialized_ = false;
    
public:
    LogBAdapter() = default;
    
    ~LogBAdapter() override {
        if (initialized_) {
            shutdown();
        }
    }
    
    // 禁止复制和移动
    LogBAdapter(const LogBAdapter&) = delete;
    LogBAdapter& operator=(const LogBAdapter&) = delete;
    LogBAdapter(LogBAdapter&&) = delete;
    LogBAdapter& operator=(LogBAdapter&&) = delete;
    
    void initialize(const std::string& log_file) override {
        if (!initialized_) {
            SETB_LOG_FILE(log_file);
            SETB_LOG_LEVEL(LogB::LogLevel::INFO);
            initialized_ = true;
        }
    }
    
    void log_info(const std::string& message) override {
        if (initialized_) {
            LOGB_INFO(message);
        }
    }
    
    void shutdown() override {
        if (initialized_) {
            // LogB的Logger会在析构时自动清理，但我们给它更多时间
            // 因为无锁队列可能需要更多时间来处理剩余消息
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            initialized_ = false;
        }
    }
    
    std::string get_name() const override {
        return "LogB (Lock-Free Queue)";
    }
    
    // 获取性能统计信息
    uint64_t get_messages_processed() const {
        return LogB::Logger::instance().get_messages_processed();
    }
    
    uint64_t get_messages_dropped() const {
        return LogB::Logger::instance().get_messages_dropped();
    }
    
    size_t get_queue_size() const {
        return LogB::Logger::instance().get_queue_size();
    }
};

#endif // LOGB_ADAPTER_H