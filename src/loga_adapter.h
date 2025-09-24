#ifndef LOGA_ADAPTER_H
#define LOGA_ADAPTER_H

#include "benchmark_framework.h"
#include "logA.h"

class LogAAdapter : public ILogger {
private:
    bool initialized_;
    
public:
    LogAAdapter() : initialized_(false) {}
    
    ~LogAAdapter() override {
        if (initialized_) {
            shutdown();
        }
    }
    
    void initialize(const std::string& log_file) override {
        if (!initialized_) {
            SET_LOG_FILE(log_file);
            SET_LOG_LEVEL(LogA::LogLevel::INFO);
            initialized_ = true;
        }
    }
    
    void log_info(const std::string& message) override {
        if (initialized_) {
            LOG_INFO(message);
        }
    }
    
    void shutdown() override {
        if (initialized_) {
            // LogA的Logger会在析构时自动清理
            // 这里给日志系统时间处理剩余消息
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            initialized_ = false;
        }
    }
    
    std::string get_name() const override {
        return "LogA (Blocking Queue)";
    }
    
    // 实现统计接口
    uint64_t get_messages_processed() const override {
        return LogA::Logger::instance().get_messages_processed();
    }
    
    uint64_t get_messages_dropped() const override {
        return LogA::Logger::instance().get_messages_dropped();
    }
};

#endif // LOGA_ADAPTER_H