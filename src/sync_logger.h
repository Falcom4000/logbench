#ifndef SYNC_LOGGER_H
#define SYNC_LOGGER_H

#include "benchmark_framework.h"
#include <fstream>
#include <mutex>
#include <chrono>
#include <iomanip>
#include <sstream>

class SyncLogger : public ILogger {
private:
    std::ofstream log_file_;
    std::mutex mutex_;
    bool initialized_ = false;
    
public:
    SyncLogger() = default;
    
    ~SyncLogger() override {
        if (initialized_) {
            shutdown();
        }
    }
    
    // 禁止复制和移动
    SyncLogger(const SyncLogger&) = delete;
    SyncLogger& operator=(const SyncLogger&) = delete;
    SyncLogger(SyncLogger&&) = delete;
    SyncLogger& operator=(SyncLogger&&) = delete;
    
    void initialize(const std::string& log_file) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!initialized_) {
            log_file_.open(log_file, std::ios::app);
            initialized_ = true;
        }
    }
    
    void log_info(const std::string& message) override {
        if (!initialized_) {
            return;
        }
        
        std::lock_guard<std::mutex> lock(mutex_);
        
        // 格式化时间戳
        auto now = std::chrono::system_clock::now();
        auto time_t = std::chrono::system_clock::to_time_t(now);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            now.time_since_epoch()) % 1000;
        
        std::stringstream ss;
        ss << std::put_time(std::localtime(&time_t), "%Y-%m-%d %H:%M:%S");
        ss << '.' << std::setfill('0') << std::setw(3) << ms.count();
        
        if (log_file_.is_open()) {
            log_file_ << "[" << ss.str() << "] [INFO] " << message << '\n';
            log_file_.flush();
        }
    }
    
    void shutdown() override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (initialized_) {
            if (log_file_.is_open()) {
                log_file_.close();
            }
            initialized_ = false;
        }
    }
    
    std::string get_name() const override {
        return "Sync Logger (Direct Write)";
    }
};

#endif // SYNC_LOGGER_H