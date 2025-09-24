#ifndef LOGA_H
#define LOGA_H

#include <iostream>
#include <string>
#include <thread>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <fstream>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <atomic>

namespace LogA {

enum class LogLevel {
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

    LogMessage(LogLevel lvl, const std::string& file, int ln, const std::string& msg)
        : level(lvl), filename(file), line(ln), message(msg), timestamp(std::chrono::system_clock::now()) {}
};

// 线程安全的阻塞队列
template<typename T>
class BlockingQueue {
private:
    std::queue<T> queue_;
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::atomic<bool> shutdown_{false};

public:
    BlockingQueue() = default;
    
    ~BlockingQueue() {
        shutdown();
    }

    void push(const T& item) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!shutdown_.load()) {
            queue_.push(item);
            condition_.notify_one();
        }
    }

    void push(T&& item) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!shutdown_.load()) {
            queue_.push(std::move(item));
            condition_.notify_one();
        }
    }

    bool pop(T& item) {
        std::unique_lock<std::mutex> lock(mutex_);
        while (queue_.empty() && !shutdown_.load()) {
            condition_.wait(lock);
        }
        
        if (queue_.empty()) {
            return false; // 队列已关闭且为空
        }
        
        item = std::move(queue_.front());
        queue_.pop();
        return true;
    }

    void shutdown() {
        shutdown_.store(true);
        condition_.notify_all();
    }

    size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.size();
    }

    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }
};

class Logger {
private:
    BlockingQueue<LogMessage> message_queue_;
    std::thread worker_thread_;
    std::ofstream log_file_;
    LogLevel min_level_;
    std::atomic<bool> running_{true};
    
    // 统计信息
    std::atomic<uint64_t> messages_processed_{0};
    std::atomic<uint64_t> messages_received_{0};

    void worker() {
        LogMessage msg(LogLevel::DEBUG, "", 0, "");
        while (running_.load() || !message_queue_.empty()) {
            if (message_queue_.pop(msg)) {
                write_log(msg);
            }
        }
    }

    void write_log(const LogMessage& msg) {
        messages_processed_.fetch_add(1, std::memory_order_relaxed);
        
        if (msg.level < min_level_) {
            return;
        }

        std::string level_str;
        switch (msg.level) {
            case LogLevel::DEBUG: level_str = "DEBUG"; break;
            case LogLevel::INFO:  level_str = "INFO";  break;
            case LogLevel::WARN:  level_str = "WARN";  break;
            case LogLevel::ERROR: level_str = "ERROR"; break;
        }

        // 格式化时间戳
        auto time_t = std::chrono::system_clock::to_time_t(msg.timestamp);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            msg.timestamp.time_since_epoch()) % 1000;

        std::stringstream ss;
        ss << std::put_time(std::localtime(&time_t), "%Y-%m-%d %H:%M:%S");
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
    explicit Logger(LogLevel min_level = LogLevel::DEBUG)
        : min_level_(min_level), worker_thread_(&Logger::worker, this) {}

    ~Logger() {
        running_.store(false);
        message_queue_.shutdown();
        if (worker_thread_.joinable()) {
            worker_thread_.join();
        }
        if (log_file_.is_open()) {
            log_file_.close();
        }
    }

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
        messages_received_.fetch_add(1, std::memory_order_relaxed);
        if (running_.load()) {
            message_queue_.push(LogMessage(level, filename, line, message));
        }
    }

    // 统计信息接口
    uint64_t get_messages_processed() const {
        return messages_processed_.load(std::memory_order_relaxed);
    }
    
    uint64_t get_messages_received() const {
        return messages_received_.load(std::memory_order_relaxed);
    }
    
    uint64_t get_messages_dropped() const {
        uint64_t received = messages_received_.load(std::memory_order_relaxed);
        uint64_t processed = messages_processed_.load(std::memory_order_relaxed);
        return (received > processed) ? (received - processed) : 0;
    }

    // 静态实例获取方法
    static Logger& instance() {
        static Logger logger;
        return logger;
    }
};

} // namespace LogA

// 方便使用的宏定义
#define LOG_DEBUG(msg) \
    do { \
        std::stringstream ss; \
        ss << msg; \
        LogA::Logger::instance().log(LogA::LogLevel::DEBUG, __FILE__, __LINE__, ss.str()); \
    } while(0)

#define LOG_INFO(msg) \
    do { \
        std::stringstream ss; \
        ss << msg; \
        LogA::Logger::instance().log(LogA::LogLevel::INFO, __FILE__, __LINE__, ss.str()); \
    } while(0)

#define LOG_WARN(msg) \
    do { \
        std::stringstream ss; \
        ss << msg; \
        LogA::Logger::instance().log(LogA::LogLevel::WARN, __FILE__, __LINE__, ss.str()); \
    } while(0)

#define LOG_ERROR(msg) \
    do { \
        std::stringstream ss; \
        ss << msg; \
        LogA::Logger::instance().log(LogA::LogLevel::ERROR, __FILE__, __LINE__, ss.str()); \
    } while(0)

// 设置日志文件的宏
#define SET_LOG_FILE(filename) LogA::Logger::instance().set_log_file(filename)

// 设置日志等级的宏
#define SET_LOG_LEVEL(level) LogA::Logger::instance().set_log_level(level)

#endif // LOGA_H