#ifndef LOGC_H
#define LOGC_H

#include "double_buffer.h"
#include <string>
#include <thread>
#include <fstream>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <atomic>

namespace LogC {

enum class LogLevel : uint8_t {
    DEBUG = 0,
    INFO = 1,
    WARN = 2,
    ERROR = 3
};

struct LogMessage {
    LogLevel level;
    std::string filename;
    int line;
    std::string message;
    std::chrono::system_clock::time_point timestamp;

    LogMessage() : level(LogLevel::INFO), line(0), timestamp(std::chrono::system_clock::now()) {}
    
    LogMessage(LogLevel lvl, std::string file, int ln, std::string msg)
        : level(lvl), filename(std::move(file)), line(ln), message(std::move(msg)), 
          timestamp(std::chrono::system_clock::now()) {}
    
    // 移动构造函数
    LogMessage(LogMessage&& other) noexcept
        : level(other.level), filename(std::move(other.filename)), 
          line(other.line), message(std::move(other.message)), 
          timestamp(other.timestamp) {}
    
    // 移动赋值操作符
    LogMessage& operator=(LogMessage&& other) noexcept {
        if (this != &other) {
            level = other.level;
            filename = std::move(other.filename);
            line = other.line;
            message = std::move(other.message);
            timestamp = other.timestamp;
        }
        return *this;
    }
    
    // 复制构造函数
    LogMessage(const LogMessage& other)
        : level(other.level), filename(other.filename), 
          line(other.line), message(other.message), 
          timestamp(other.timestamp) {}
    
    // 复制赋值操作符
    LogMessage& operator=(const LogMessage& other) {
        if (this != &other) {
            level = other.level;
            filename = other.filename;
            line = other.line;
            message = other.message;
            timestamp = other.timestamp;
        }
        return *this;
    }
};

class Logger {
private:
    // 使用双缓冲区队列
    DoubleBuffer::DoubleBufferQueue<LogMessage> message_queue_;
    std::thread worker_thread_;
    std::ofstream log_file_;
    LogLevel min_level_;
    std::atomic<bool> running_{true};
    
    // 性能统计
    std::atomic<uint64_t> messages_processed_{0};
    std::atomic<uint64_t> messages_dropped_{0};
    std::atomic<uint64_t> write_failures_{0};

    void worker() {
        LogMessage msg;
        
        while (running_.load(std::memory_order_acquire) || 
               message_queue_.get_read_buffer_usage() > 0) {
            
            if (message_queue_.pop(msg)) {
                write_log(msg);
                messages_processed_.fetch_add(1, std::memory_order_relaxed);
            } else {
                // 短暂让出CPU，避免忙等
                std::this_thread::yield();
            }
        }
        
        // 处理剩余消息
        while (message_queue_.pop(msg)) {
            write_log(msg);
            messages_processed_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void write_log(const LogMessage& msg) {
        if (msg.level < min_level_) {
            return;
        }

        const char* level_str;
        switch (msg.level) {
            case LogLevel::DEBUG: level_str = "DEBUG"; break;
            case LogLevel::INFO:  level_str = "INFO";  break;
            case LogLevel::WARN:  level_str = "WARN";  break;
            case LogLevel::ERROR: level_str = "ERROR"; break;
            default: level_str = "UNKNOWN"; break;
        }

        // 格式化时间戳
        auto time_t = std::chrono::system_clock::to_time_t(msg.timestamp);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            msg.timestamp.time_since_epoch()) % 1000;

        // 使用线程安全的时间格式化
        std::stringstream ss;
        {
            std::tm tm_buf{};
            #ifdef _WIN32
                localtime_s(&tm_buf, &time_t);
            #else
                localtime_r(&time_t, &tm_buf);
            #endif
            ss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S");
        }
        ss << '.' << std::setfill('0') << std::setw(3) << ms.count();

        // 提取文件名（不包含路径）
        std::string filename = msg.filename;
        size_t pos = filename.find_last_of("/\\");
        if (pos != std::string::npos) {
            filename = filename.substr(pos + 1);
        }

        // 只输出到文件（如果文件已打开）
        if (log_file_.is_open()) {
            log_file_ << "[" << ss.str() << "] "
                      << "[" << level_str << "] "
                      << "[" << filename << ":" << msg.line << "] "
                      << msg.message << '\n';
            log_file_.flush();
        }
    }

public:
    explicit Logger(LogLevel min_level = LogLevel::DEBUG, size_t buffer_size = 3276800)
        : message_queue_(buffer_size), min_level_(min_level), 
          worker_thread_(&Logger::worker, this) {}

    ~Logger() {
        running_.store(false, std::memory_order_release);
        
        // 等待缓冲区清空或超时
        auto start = std::chrono::steady_clock::now();
        while ((message_queue_.get_read_buffer_usage() > 0 || 
                message_queue_.get_write_buffer_usage() > 0) && 
               std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2000)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        
        message_queue_.shutdown();
        
        if (worker_thread_.joinable()) {
            worker_thread_.join();
        }
        
        if (log_file_.is_open()) {
            log_file_.close();
        }
    }

    // 禁止复制和移动
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    Logger(Logger&&) = delete;
    Logger& operator=(Logger&&) = delete;

    void set_log_file(const std::string& filename) {
        if (log_file_.is_open()) {
            log_file_.close();
        }
        log_file_.open(filename, std::ios::app);
    }

    void set_log_level(LogLevel level) {
        min_level_ = level;
    }

    void log(LogLevel level, const std::string& filename, int line, const std::string& message) {
        if (running_.load(std::memory_order_acquire)) {
            LogMessage msg(level, filename, line, message);
            
            // 使用双缓冲区的高性能写入
            if (!message_queue_.push(std::move(msg))) {
                write_failures_.fetch_add(1, std::memory_order_relaxed);
                
                // 重试一次（缓冲区可能刚刚交换）
                if (!message_queue_.push(LogMessage(level, filename, line, message))) {
                    messages_dropped_.fetch_add(1, std::memory_order_relaxed);
                }
            }
        } else {
            messages_dropped_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // 获取性能统计
    uint64_t get_messages_processed() const {
        return messages_processed_.load(std::memory_order_relaxed);
    }
    
    uint64_t get_messages_dropped() const {
        return messages_dropped_.load(std::memory_order_relaxed);
    }
    
    uint64_t get_write_failures() const {
        return write_failures_.load(std::memory_order_relaxed);
    }
    
    uint64_t get_total_writes() const {
        return message_queue_.get_total_writes();
    }
    
    uint64_t get_total_reads() const {
        return message_queue_.get_total_reads();
    }
    
    uint64_t get_swap_count() const {
        return message_queue_.get_swap_count();
    }
    
    size_t get_write_buffer_usage() const {
        return message_queue_.get_write_buffer_usage();
    }
    
    size_t get_read_buffer_usage() const {
        return message_queue_.get_read_buffer_usage();
    }

    // 静态实例获取方法
    static Logger& instance() {
        static Logger logger;
        return logger;
    }
};

} // namespace LogC

// 方便使用的宏定义
#define LOGC_DEBUG(msg) \
    do { \
        std::stringstream ss; \
        ss << msg; \
        LogC::Logger::instance().log(LogC::LogLevel::DEBUG, __FILE__, __LINE__, ss.str()); \
    } while(0)

#define LOGC_INFO(msg) \
    do { \
        std::stringstream ss; \
        ss << msg; \
        LogC::Logger::instance().log(LogC::LogLevel::INFO, __FILE__, __LINE__, ss.str()); \
    } while(0)

#define LOGC_WARN(msg) \
    do { \
        std::stringstream ss; \
        ss << msg; \
        LogC::Logger::instance().log(LogC::LogLevel::WARN, __FILE__, __LINE__, ss.str()); \
    } while(0)

#define LOGC_ERROR(msg) \
    do { \
        std::stringstream ss; \
        ss << msg; \
        LogC::Logger::instance().log(LogC::LogLevel::ERROR, __FILE__, __LINE__, ss.str()); \
    } while(0)

// 设置日志文件的宏
#define SETC_LOG_FILE(filename) LogC::Logger::instance().set_log_file(filename)

// 设置日志等级的宏
#define SETC_LOG_LEVEL(level) LogC::Logger::instance().set_log_level(level)

#endif // LOGC_H