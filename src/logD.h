#ifndef LOGD_H
#define LOGD_H

#include <string>
#include <thread>
#include <atomic>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>

namespace LogD {

enum class LogLevel : uint8_t {
    DEBUG = 0,
    INFO = 1,
    WARN = 2,
    ERROR = 3
};

// 超低延时日志消息结构（固定大小，避免动态分配）
struct alignas(64) LogEntry {
    std::atomic<bool> ready{false};        // 消息是否就绪
    LogLevel level{LogLevel::INFO};
    char filename[64];                      // 固定大小文件名
    int line{0};
    char message[256];                      // 固定大小消息
    uint64_t timestamp_ns{0};              // 纳秒级时间戳
    char padding[32];                      // 缓存行对齐
    
    LogEntry() {
        memset(filename, 0, sizeof(filename));
        memset(message, 0, sizeof(message));
        memset(padding, 0, sizeof(padding));
    }
    
    // 拷贝构造和赋值
    LogEntry(const LogEntry& other) 
        : ready(other.ready.load()), level(other.level), line(other.line), 
          timestamp_ns(other.timestamp_ns) {
        memcpy(filename, other.filename, sizeof(filename));
        memcpy(message, other.message, sizeof(message));
        memcpy(padding, other.padding, sizeof(padding));
    }
    
    LogEntry& operator=(const LogEntry& other) {
        if (this != &other) {
            ready.store(other.ready.load());
            level = other.level;
            line = other.line;
            timestamp_ns = other.timestamp_ns;
            memcpy(filename, other.filename, sizeof(filename));
            memcpy(message, other.message, sizeof(message));
            memcpy(padding, other.padding, sizeof(padding));
        }
        return *this;
    }
    
    void set_data(LogLevel lvl, const std::string& file, int ln, const std::string& msg) {
        level = lvl;
        line = ln;
        
        // 高效字符串复制，避免动态分配
        size_t file_len = std::min(file.length(), sizeof(filename) - 1);
        memcpy(filename, file.c_str(), file_len);
        filename[file_len] = '\0';
        
        size_t msg_len = std::min(msg.length(), sizeof(message) - 1);
        memcpy(message, msg.c_str(), msg_len);
        message[msg_len] = '\0';
        
        // 获取高精度时间戳
        auto now = std::chrono::high_resolution_clock::now();
        timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            now.time_since_epoch()).count();
        
        // 使用release语义确保数据完整性
        ready.store(true, std::memory_order_release);
    }
    
    void reset() {
        ready.store(false, std::memory_order_relaxed);
    }
};

// 超低延时环形缓冲区
class UltraLowLatencyRingBuffer {
private:
    LogEntry* entries_;
    size_t capacity_;
    alignas(64) std::atomic<size_t> write_pos_{0};
    alignas(64) std::atomic<size_t> read_pos_{0};
    
public:
    explicit UltraLowLatencyRingBuffer(size_t capacity) : capacity_(capacity) {
        // 使用内存映射，避免页错误延时
        entries_ = static_cast<LogEntry*>(
            mmap(nullptr, capacity * sizeof(LogEntry), 
                 PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
        
        if (entries_ == MAP_FAILED) {
            throw std::runtime_error("Failed to allocate memory for ring buffer");
        }
        
        // 预热内存页，避免运行时页错误
        for (size_t i = 0; i < capacity; ++i) {
            new (&entries_[i]) LogEntry();
        }
    }
    
    ~UltraLowLatencyRingBuffer() {
        if (entries_ != MAP_FAILED) {
            munmap(entries_, capacity_ * sizeof(LogEntry));
        }
    }
    
    // 禁止复制和移动
    UltraLowLatencyRingBuffer(const UltraLowLatencyRingBuffer&) = delete;
    UltraLowLatencyRingBuffer& operator=(const UltraLowLatencyRingBuffer&) = delete;
    
    // 超低延时写入（前端调用）
    bool try_write(LogLevel level, const std::string& filename, int line, const std::string& message) {
        size_t pos = write_pos_.load(std::memory_order_relaxed);
        size_t next_pos = (pos + 1) % capacity_;
        
        // 检查是否会覆盖未读数据
        if (next_pos == read_pos_.load(std::memory_order_acquire)) {
            return false; // 缓冲区满
        }
        
        // 原子性获取写入位置
        if (!write_pos_.compare_exchange_weak(pos, next_pos, std::memory_order_acq_rel)) {
            return false; // 被其他线程抢占
        }
        
        // 快速写入数据（无锁，无动态分配）
        entries_[pos].set_data(level, filename, line, message);
        return true;
    }
    
    // 读取数据（后端调用）
    bool try_read(LogEntry& entry) {
        size_t pos = read_pos_.load(std::memory_order_relaxed);
        
        if (pos == write_pos_.load(std::memory_order_acquire)) {
            return false; // 没有数据
        }
        
        // 检查数据是否就绪
        if (!entries_[pos].ready.load(std::memory_order_acquire)) {
            return false; // 数据还未写完
        }
        
        // 复制数据
        entry = entries_[pos];
        entries_[pos].reset();
        
        // 更新读取位置
        read_pos_.store((pos + 1) % capacity_, std::memory_order_release);
        return true;
    }
    
    size_t size() const {
        size_t w = write_pos_.load(std::memory_order_acquire);
        size_t r = read_pos_.load(std::memory_order_acquire);
        return (w >= r) ? (w - r) : (capacity_ - r + w);
    }
    
    bool empty() const {
        return read_pos_.load(std::memory_order_acquire) == 
               write_pos_.load(std::memory_order_acquire);
    }
};

// 超低延时日志器
class Logger {
private:
    UltraLowLatencyRingBuffer ring_buffer_;
    LogLevel min_level_;
    std::atomic<bool> running_{true};
    std::thread worker_thread_;
    int log_fd_{-1};
    
    // 性能统计
    std::atomic<uint64_t> messages_processed_{0};
    std::atomic<uint64_t> messages_dropped_{0};
    std::atomic<uint64_t> total_frontend_time_ns_{0};
    
    void worker() {
        LogEntry entry;
        char buffer[512];
        
        while (running_.load(std::memory_order_acquire) || !ring_buffer_.empty()) {
            if (ring_buffer_.try_read(entry)) {
                write_log(entry, buffer);
                messages_processed_.fetch_add(1, std::memory_order_relaxed);
            } else {
                // 短暂休眠，避免CPU占用过高
                std::this_thread::sleep_for(std::chrono::microseconds(1));
            }
        }
    }
    
    void write_log(const LogEntry& entry, char* buffer) {
        if (log_fd_ == -1) return;
        
        const char* level_str;
        switch (entry.level) {
            case LogLevel::DEBUG: level_str = "DEBUG"; break;
            case LogLevel::INFO:  level_str = "INFO";  break;
            case LogLevel::WARN:  level_str = "WARN";  break;
            case LogLevel::ERROR: level_str = "ERROR"; break;
            default: level_str = "UNKNOWN"; break;
        }
        
        // 将纳秒时间戳转换为可读格式
        auto tp = std::chrono::system_clock::time_point(
            std::chrono::nanoseconds(entry.timestamp_ns));
        auto time_t = std::chrono::system_clock::to_time_t(tp);
        auto ns = entry.timestamp_ns % 1000000000;
        
        struct tm* tm_info = std::localtime(&time_t);
        
        // 高效格式化（避免stringstream开销）
        int len = snprintf(buffer, 512,
            "[%04d-%02d-%02d %02d:%02d:%02d.%09ld] [%s] [%s:%d] %s\n",
            tm_info->tm_year + 1900, tm_info->tm_mon + 1, tm_info->tm_mday,
            tm_info->tm_hour, tm_info->tm_min, tm_info->tm_sec, ns,
            level_str, entry.filename, entry.line, entry.message);
        
        // 直接写入文件描述符，避免缓冲开销
        write(log_fd_, buffer, len);
    }

public:
    explicit Logger(LogLevel min_level = LogLevel::DEBUG, size_t buffer_size = 3276800)
        : ring_buffer_(buffer_size), min_level_(min_level), 
          worker_thread_(&Logger::worker, this) {}

    ~Logger() {
        running_.store(false, std::memory_order_release);
        
        if (worker_thread_.joinable()) {
            worker_thread_.join();
        }
        
        if (log_fd_ != -1) {
            close(log_fd_);
        }
    }

    // 禁止复制和移动
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    Logger(Logger&&) = delete;
    Logger& operator=(Logger&&) = delete;

    void set_log_file(const std::string& filename) {
        if (log_fd_ != -1) {
            close(log_fd_);
        }
        log_fd_ = open(filename.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
    }

    void set_log_level(LogLevel level) {
        min_level_ = level;
    }

    // 超低延时日志函数（前端调用）
    void log(LogLevel level, const std::string& filename, int line, const std::string& message) {
        if (level < min_level_) {
            return;
        }
        
        auto start_time = std::chrono::high_resolution_clock::now();
        
        // 尝试快速写入，失败则丢弃（确保低延时）
        if (!ring_buffer_.try_write(level, filename, line, message)) {
            messages_dropped_.fetch_add(1, std::memory_order_relaxed);
        }
        
        auto end_time = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(
            end_time - start_time).count();
        total_frontend_time_ns_.fetch_add(duration, std::memory_order_relaxed);
    }

    // 性能统计
    uint64_t get_messages_processed() const {
        return messages_processed_.load(std::memory_order_acquire);
    }

    uint64_t get_messages_dropped() const {
        return messages_dropped_.load(std::memory_order_acquire);
    }
    
    double get_average_frontend_latency_ns() const {
        uint64_t total_time = total_frontend_time_ns_.load(std::memory_order_acquire);
        uint64_t total_calls = messages_processed_.load(std::memory_order_acquire) + 
                              messages_dropped_.load(std::memory_order_acquire);
        return total_calls > 0 ? static_cast<double>(total_time) / total_calls : 0.0;
    }

    size_t get_queue_size() const {
        return ring_buffer_.size();
    }

    // 便利宏
    void debug(const std::string& filename, int line, const std::string& message) {
        log(LogLevel::DEBUG, filename, line, message);
    }

    void info(const std::string& filename, int line, const std::string& message) {
        log(LogLevel::INFO, filename, line, message);
    }

    void warn(const std::string& filename, int line, const std::string& message) {
        log(LogLevel::WARN, filename, line, message);
    }

    void error(const std::string& filename, int line, const std::string& message) {
        log(LogLevel::ERROR, filename, line, message);
    }
};

} // namespace LogD

// 便利宏定义
#define LOGD_DEBUG(logger, msg) (logger).debug(__FILE__, __LINE__, msg)
#define LOGD_INFO(logger, msg) (logger).info(__FILE__, __LINE__, msg)
#define LOGD_WARN(logger, msg) (logger).warn(__FILE__, __LINE__, msg)
#define LOGD_ERROR(logger, msg) (logger).error(__FILE__, __LINE__, msg)

#endif // LOGD_H