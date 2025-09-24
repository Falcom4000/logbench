#ifndef LOGC_ADAPTER_H
#define LOGC_ADAPTER_H

#include "benchmark_framework.h"
#include "logC.h"
#include <chrono>
#include <thread>

class LogCAdapter : public ILogger {
private:
    LogC::Logger logger_;
    bool initialized_ = false;
    
public:
    LogCAdapter() : logger_(LogC::LogLevel::DEBUG, 3276800) {
    }
    
    ~LogCAdapter() override {
        if (initialized_) {
            shutdown();
        }
    }
    
    // 禁止复制和移动
    LogCAdapter(const LogCAdapter&) = delete;
    LogCAdapter& operator=(const LogCAdapter&) = delete;
    LogCAdapter(LogCAdapter&&) = delete;
    LogCAdapter& operator=(LogCAdapter&&) = delete;
    
    void initialize(const std::string& log_file) override {
        if (!initialized_) {
            SETC_LOG_FILE(log_file);
            SETC_LOG_LEVEL(LogC::LogLevel::INFO);
            initialized_ = true;
        }
    }
    
    void log_info(const std::string& message) override {
        if (initialized_) {
            LOGC_INFO(message);
        }
    }
    
    void shutdown() override {
        if (initialized_) {
            // LogC的双缓冲区可能需要更多时间来处理剩余消息
            // 给它足够的时间来交换缓冲区和处理数据
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            initialized_ = false;
        }
    }
    
    std::string get_name() const override {
        return "LogC (Double Buffer)";
    }
    
    // 获取详细的性能统计信息
    uint64_t get_messages_processed() const {
        return LogC::Logger::instance().get_messages_processed();
    }
    
    uint64_t get_messages_dropped() const {
        return LogC::Logger::instance().get_messages_dropped();
    }
    
    uint64_t get_write_failures() const {
        return LogC::Logger::instance().get_write_failures();
    }
    
    uint64_t get_total_writes() const {
        return LogC::Logger::instance().get_total_writes();
    }
    
    uint64_t get_total_reads() const {
        return LogC::Logger::instance().get_total_reads();
    }
    
    uint64_t get_swap_count() const {
        return LogC::Logger::instance().get_swap_count();
    }
    
    size_t get_write_buffer_usage() const {
        return LogC::Logger::instance().get_write_buffer_usage();
    }
    
    size_t get_read_buffer_usage() const {
        return LogC::Logger::instance().get_read_buffer_usage();
    }
};

#endif // LOGC_ADAPTER_H