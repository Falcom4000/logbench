#pragma once

#include <string>
#include <variant>
#include <vector>
#include <atomic>
#include <thread>
#include <chrono>
#include <memory>
#include <fstream>
#include <iostream>
#include <mutex>
#include <condition_variable>
#include <sstream>
#include <cstring>
#include <iomanip>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

namespace LogF {

// ==================== RDTSC 时钟周期测量 ====================

// 内联汇编获取CPU时钟周期
inline uint64_t rdtsc() {
    uint32_t lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

// RDTSC性能统计结构
struct RdtscStats {
    std::atomic<uint64_t> total_cycles{0};
    std::atomic<uint64_t> total_calls{0};
    std::atomic<uint64_t> min_cycles{UINT64_MAX};
    std::atomic<uint64_t> max_cycles{0};
    
    void record_measurement(uint64_t cycles) {
        total_cycles.fetch_add(cycles, std::memory_order_relaxed);
        total_calls.fetch_add(1, std::memory_order_relaxed);
        
        // 更新最小值
        uint64_t current_min = min_cycles.load(std::memory_order_relaxed);
        while (cycles < current_min && 
               !min_cycles.compare_exchange_weak(current_min, cycles, std::memory_order_relaxed)) {
            // 重试直到成功更新
        }
        
        // 更新最大值
        uint64_t current_max = max_cycles.load(std::memory_order_relaxed);
        while (cycles > current_max && 
               !max_cycles.compare_exchange_weak(current_max, cycles, std::memory_order_relaxed)) {
            // 重试直到成功更新
        }
    }
    
    double get_average_cycles() const {
        uint64_t calls = total_calls.load(std::memory_order_relaxed);
        if (calls == 0) return 0.0;
        return static_cast<double>(total_cycles.load(std::memory_order_relaxed)) / calls;
    }
    
    uint64_t get_min_cycles() const {
        uint64_t min_val = min_cycles.load(std::memory_order_relaxed);
        return (min_val == UINT64_MAX) ? 0 : min_val;
    }
    
    uint64_t get_max_cycles() const {
        return max_cycles.load(std::memory_order_relaxed);
    }
    
    uint64_t get_total_calls() const {
        return total_calls.load(std::memory_order_relaxed);
    }
    
    void reset() {
        total_cycles.store(0, std::memory_order_relaxed);
        total_calls.store(0, std::memory_order_relaxed);
        min_cycles.store(UINT64_MAX, std::memory_order_relaxed);
        max_cycles.store(0, std::memory_order_relaxed);
    }
};

// 双重延时统计结构
struct DualLatencyStats {
    RdtscStats frontend_stats;    // 前端延时：从log()调用到消息进入缓冲区
    RdtscStats end_to_end_stats;  // 端到端延时：从log()调用到消息写入文件
    
    void print_stats() const {
        std::cout << "\n=== 前端延时统计 (Frontend Latency) ===" << std::endl;
        std::cout << "  Total log calls: " << frontend_stats.get_total_calls() << std::endl;
        std::cout << "  Average cycles: " << frontend_stats.get_average_cycles() << " cycles" << std::endl;
        std::cout << "  Minimum cycles: " << frontend_stats.get_min_cycles() << " cycles" << std::endl;
        std::cout << "  Maximum cycles: " << frontend_stats.get_max_cycles() << " cycles" << std::endl;
        std::cout << "  Estimated time (assuming 3GHz CPU): " << (frontend_stats.get_average_cycles() / 3.0) << " ns" << std::endl;
        
        std::cout << "\n=== 端到端延时统计 (End-to-End Latency) ===" << std::endl;
        std::cout << "  Total log calls: " << end_to_end_stats.get_total_calls() << std::endl;
        std::cout << "  Average cycles: " << end_to_end_stats.get_average_cycles() << " cycles" << std::endl;
        std::cout << "  Minimum cycles: " << end_to_end_stats.get_min_cycles() << " cycles" << std::endl;
        std::cout << "  Maximum cycles: " << end_to_end_stats.get_max_cycles() << " cycles" << std::endl;
        std::cout << "  Estimated time (assuming 3GHz CPU): " << (end_to_end_stats.get_average_cycles() / 3.0) << " ns" << std::endl;
        
        double backend_cycles = end_to_end_stats.get_average_cycles() - frontend_stats.get_average_cycles();
        std::cout << "\n=== 后端延时统计 (Backend Processing) ===" << std::endl;
        std::cout << "  Average backend cycles: " << backend_cycles << " cycles" << std::endl;
        std::cout << "  Estimated backend time: " << (backend_cycles / 3.0) << " ns" << std::endl;
    }
};

// ==================== 数据类型定义 ====================

// 支持的日志参数类型
using LogValue = std::variant<
    int, long, long long,
    unsigned int, unsigned long, unsigned long long,
    float, double,
    char, const char*, std::string,
    bool, void*
>;

// 日志级别
enum class LogLevel {
    DEBUG = 0,
    INFO = 1,
    WARN = 2,
    ERROR = 3,
    FATAL = 4
};

// 格式化片段（简化版）
struct FormatSegment {
    std::string text;          // 文本部分
    bool is_placeholder;       // 是否为占位符
    
    FormatSegment() : is_placeholder(false) {}
    FormatSegment(const std::string& t, bool placeholder = false) 
        : text(t), is_placeholder(placeholder) {}
};

// 日志消息结构
struct LogMessage {
    LogLevel level;
    std::chrono::high_resolution_clock::time_point timestamp;
    std::thread::id thread_id;
    std::vector<FormatSegment> segments;  // 格式化片段
    std::vector<LogValue> values;         // 参数值
    
    LogMessage() : level(LogLevel::INFO), timestamp(std::chrono::high_resolution_clock::now()),
                   thread_id(std::this_thread::get_id()) {}
};

// ==================== 线程独立环形缓冲区 ====================

template<size_t SIZE = 1024>
class ThreadLocalRingBuffer {
private:
    alignas(64) LogMessage buffer_[SIZE];
    alignas(64) std::atomic<size_t> head_{0};
    alignas(64) std::atomic<size_t> tail_{0};
    
public:
    ThreadLocalRingBuffer() = default;
    
    // 非阻塞写入
    bool try_push(LogMessage&& msg) {
        size_t current_tail = tail_.load(std::memory_order_relaxed);
        size_t next_tail = (current_tail + 1) % SIZE;
        
        if (next_tail == head_.load(std::memory_order_acquire)) {
            return false; // 缓冲区满
        }
        
        buffer_[current_tail] = std::move(msg);
        tail_.store(next_tail, std::memory_order_release);
        return true;
    }
    
    // 批量提取消息
    size_t extract_messages(std::vector<LogMessage>& messages, size_t max_count = SIZE) {
        size_t count = 0;
        size_t current_head = head_.load(std::memory_order_relaxed);
        size_t current_tail = tail_.load(std::memory_order_acquire);
        
        while (current_head != current_tail && count < max_count) {
            messages.emplace_back(std::move(buffer_[current_head]));
            current_head = (current_head + 1) % SIZE;
            count++;
        }
        
        head_.store(current_head, std::memory_order_release);
        return count;
    }
    
    bool empty() const {
        return head_.load(std::memory_order_relaxed) == tail_.load(std::memory_order_relaxed);
    }
    
    size_t size() const {
        size_t h = head_.load(std::memory_order_relaxed);
        size_t t = tail_.load(std::memory_order_relaxed);
        return (t >= h) ? (t - h) : (SIZE - h + t);
    }
};

// ==================== 简化双缓冲区系统 ====================

template<size_t BUFFER_SIZE = 128000>
class DoubleBuffer {
private:
    struct Buffer {
        alignas(64) std::array<LogMessage, BUFFER_SIZE> messages;  // 预分配固定大小数组
        alignas(64) std::atomic<size_t> write_index{0};
        
        Buffer() = default;
        
        void reset() {
            write_index.store(0, std::memory_order_relaxed);
        }
    };
    
    alignas(64) Buffer buffers_[2];
    alignas(64) std::atomic<int> active_buffer_{0};    // 当前写入的缓冲区：0或1
    
public:
    DoubleBuffer() = default;
    
    // 前端写入消息 - 简化版本
    bool write_message(LogMessage&& msg) {
        int active = active_buffer_.load(std::memory_order_acquire);
        Buffer& buffer = buffers_[active];
        
        // 原子性地获取写入位置
        size_t current_index = buffer.write_index.load(std::memory_order_relaxed);
        if (current_index >= BUFFER_SIZE) {
            return false; // 缓冲区满
        }
        
        // 使用 compare_exchange 确保原子性
        if (buffer.write_index.compare_exchange_weak(current_index, current_index + 1, std::memory_order_acq_rel)) {
            // 安全写入消息到预分配的数组
            buffer.messages[current_index] = std::move(msg);
            return true;
        }
        
        return false; // CAS失败，重试由调用方决定
    }
    
    // 批量写入消息 - 简化版
    bool write_messages(std::vector<LogMessage>& messages) {
        if (messages.empty()) return true;
        
        // 逐个写入以保持简单性
        for (auto& msg : messages) {
            if (!write_message(std::move(msg))) {
                return false; // 任一失败即返回
            }
        }
        return true;
    }
    
    // 后端消费数据 - 简化版本
    std::vector<LogMessage> consume_messages() {
        // 获取非活跃缓冲区（消费缓冲区）
        int active = active_buffer_.load(std::memory_order_acquire);
        int consumer_buffer = 1 - active;
        Buffer& buffer = buffers_[consumer_buffer];
        
        // 提取消息
        std::vector<LogMessage> result;
        size_t count = buffer.write_index.load(std::memory_order_acquire);
        if (count > 0) {
            result.reserve(count);
            for (size_t i = 0; i < count; ++i) {
                result.emplace_back(std::move(buffer.messages[i]));
            }
            buffer.reset();
        }
        
        return result;
    }
    
    // 交换缓冲区 - 简化版本：仅在消费完成后交换
    void swap_buffers() {
        // 获取当前活跃缓冲区
        int current = active_buffer_.load(std::memory_order_relaxed);
        int new_active = 1 - current;
        
        // 检查待交换的缓冲区是否已被消费（即write_index为0）
        if (buffers_[new_active].write_index.load(std::memory_order_acquire) == 0) {
            // 原子性地交换活跃缓冲区
            active_buffer_.store(new_active, std::memory_order_release);
        }
        // 如果待交换的缓冲区还有未消费的数据，就不交换，继续使用当前缓冲区
    }
    
    // 获取当前写入缓冲区的消息数量
    size_t get_active_buffer_size() const {
        int active = active_buffer_.load(std::memory_order_acquire);
        return buffers_[active].write_index.load(std::memory_order_acquire);
    }
};

// ==================== 格式化解析器（简化版） ====================

class FormatParser {
public:
    static std::vector<FormatSegment> parse_format(const std::string& format_str) {
        std::vector<FormatSegment> segments;
        size_t pos = 0;
        size_t len = format_str.length();
        
        while (pos < len) {
            size_t percent_pos = format_str.find('%', pos);
            
            if (percent_pos == std::string::npos) {
                // 剩余的都是文本
                if (pos < len) {
                    segments.emplace_back(format_str.substr(pos), false);
                }
                break;
            }
            
            // 添加占位符前的文本
            if (percent_pos > pos) {
                segments.emplace_back(format_str.substr(pos, percent_pos - pos), false);
            }
            
            // 添加占位符
            segments.emplace_back("%", true);
            pos = percent_pos + 1;
        }
        
        return segments;
    }
};

// ==================== 值访问器（简化版，用于格式化输出） ====================

class ValueFormatter {
public:
    static std::string format_value(const LogValue& value, const FormatSegment& /* segment */) {
        return std::visit([](const auto& v) -> std::string {
            using T = std::decay_t<decltype(v)>;
            
            if constexpr (std::is_arithmetic_v<T>) {
                return std::to_string(v);
            } else if constexpr (std::is_same_v<T, const char*>) {
                return std::string(v ? v : "(null)");
            } else if constexpr (std::is_same_v<T, std::string>) {
                return v;
            } else if constexpr (std::is_same_v<T, char>) {
                return std::string(1, v);
            } else if constexpr (std::is_same_v<T, bool>) {
                return v ? "true" : "false";
            } else if constexpr (std::is_same_v<T, void*>) {
                std::ostringstream oss;
                oss << "0x" << std::hex << reinterpret_cast<uintptr_t>(v);
                return oss.str();
            } else {
                return "unknown_type";
            }
        }, value);
    }
};

// ==================== 后端写入器（mmap预热版本） ====================

class MmapFileWriter {
private:
    static constexpr size_t MMAP_SIZE = 64 * 1024 * 1024;  // 64MB
    static constexpr size_t MAX_LOG_SIZE = 1024;           // 单条日志最大长度
    
    int fd_;
    char* mmap_ptr_;
    size_t current_offset_;
    size_t total_size_;
    std::mutex write_mutex_;
    std::string filename_;
    
    // 预分配的缓冲区用于格式化
    thread_local static char format_buffer_[MAX_LOG_SIZE];
    
public:
    explicit MmapFileWriter(const std::string& filename) 
        : fd_(-1), mmap_ptr_(nullptr), current_offset_(0), total_size_(MMAP_SIZE), filename_(filename) {
        
        // 打开文件
        fd_ = open(filename.c_str(), O_CREAT | O_RDWR, 0644);
        if (fd_ == -1) {
            throw std::runtime_error("Failed to open log file: " + filename);
        }
        
        // 获取文件当前大小
        struct stat st = {};
        if (fstat(fd_, &st) == 0 && st.st_size > 0) {
            current_offset_ = static_cast<size_t>(st.st_size);
        }
        
        // 计算需要的总大小
        size_t required_size = current_offset_ + total_size_;
        
        // 扩展文件到所需大小
        if (ftruncate(fd_, static_cast<off_t>(required_size)) == -1) {
            close(fd_);
            throw std::runtime_error("Failed to extend file");
        }
        
        // 创建内存映射 - 从文件开始映射整个区域
        mmap_ptr_ = static_cast<char*>(mmap(nullptr, required_size, 
                                           PROT_READ | PROT_WRITE, MAP_SHARED, 
                                           fd_, 0));
        if (mmap_ptr_ == MAP_FAILED) {
            close(fd_);
            throw std::runtime_error("Failed to create memory mapping");
        }
        
        // 更新实际映射大小
        total_size_ = required_size;
        
        // 预热内存页面（提前触发page fault）
        if (madvise(mmap_ptr_, total_size_, MADV_WILLNEED) == -1) {
            // madvise失败不是致命错误，继续执行
        }
        
        // 通过写入每个页面来预热（从当前偏移开始）
        static constexpr size_t PAGE_SIZE = 4096;
        for (size_t i = current_offset_; i < total_size_; i += PAGE_SIZE) {
            volatile char* touch = mmap_ptr_ + i;
            *touch = 0;  // 触发page fault
        }
    }
    
    ~MmapFileWriter() {
        try {
            if (mmap_ptr_ != nullptr && mmap_ptr_ != MAP_FAILED) {
                // 同步数据到磁盘
                msync(mmap_ptr_, current_offset_, MS_SYNC);
                munmap(mmap_ptr_, total_size_);
                mmap_ptr_ = nullptr;
            }
            
            if (fd_ != -1) {
                // 截断文件到实际使用的大小
                if (ftruncate(fd_, static_cast<off_t>(current_offset_)) == -1) {
                    // Ignore error during destruction
                }
                close(fd_);
                fd_ = -1;
            }
        } catch (...) {
            // Suppress all exceptions in destructor
        }
    }
    
    // 禁用拷贝和移动
    MmapFileWriter(const MmapFileWriter&) = delete;
    MmapFileWriter& operator=(const MmapFileWriter&) = delete;
    MmapFileWriter(MmapFileWriter&&) = delete;
    MmapFileWriter& operator=(MmapFileWriter&&) = delete;
    
    void write_message(const LogMessage& msg) {
        // 格式化到线程本地缓冲区
        size_t written = format_message_to_buffer(msg, format_buffer_, MAX_LOG_SIZE);
        
        if (written > 0) {
            std::lock_guard<std::mutex> lock(write_mutex_);
            
            // 检查空间是否足够
            if (current_offset_ + written >= total_size_) {
                // 扩展文件和映射
                expand_mapping(written);
            }
            
            // 直接内存拷贝（最快的写入方式）
            std::memcpy(mmap_ptr_ + current_offset_, format_buffer_, written);
            current_offset_ += written;
        }
    }
    
    void write_messages(const std::vector<LogMessage>& messages) {
        if (messages.empty()) return;
        
        std::lock_guard<std::mutex> lock(write_mutex_);
        
        for (const auto& msg : messages) {
            size_t written = format_message_to_buffer(msg, format_buffer_, MAX_LOG_SIZE);
            
            if (written > 0) {
                // 检查空间
                if (current_offset_ + written >= total_size_) {
                    expand_mapping(written);
                }
                
                std::memcpy(mmap_ptr_ + current_offset_, format_buffer_, written);
                current_offset_ += written;
            }
        }
    }
    
    void flush() {
        std::lock_guard<std::mutex> lock(write_mutex_);
        if (mmap_ptr_) {
            msync(mmap_ptr_, current_offset_, MS_ASYNC);
        }
    }
    
private:
    static size_t format_message_to_buffer(const LogMessage& msg, char* buffer, size_t buffer_size) {
        // 快速格式化到缓冲区
        auto now = std::chrono::system_clock::now();
        auto time_t = std::chrono::system_clock::to_time_t(now);
        auto tm = *std::localtime(&time_t);
        
        // 获取日志级别字符串
        const char* level_strs[] = {"DEBUG", "INFO", "WARN", "ERROR", "FATAL"};
        const char* level_str = level_strs[static_cast<int>(msg.level)];
        
        // 格式化时间戳和头部
        int header_len = std::snprintf(buffer, buffer_size,
                                      "[%04d-%02d-%02d %02d:%02d:%02d] [%s] [%lu] ",
                                      tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                                      tm.tm_hour, tm.tm_min, tm.tm_sec,
                                      level_str,
                                      std::hash<std::thread::id>{}(msg.thread_id));
        
        if (header_len < 0 || static_cast<size_t>(header_len) >= buffer_size) {
            return 0;
        }
        
        // 格式化消息内容
        size_t remaining = buffer_size - static_cast<size_t>(header_len);
        char* content_start = buffer + header_len;
        size_t content_len = 0;
        
        size_t value_index = 0;
        for (const auto& segment : msg.segments) {
            if (segment.is_placeholder && value_index < msg.values.size()) {
                // 格式化参数值
                std::string formatted = ValueFormatter::format_value(msg.values[value_index], segment);
                size_t formatted_len = formatted.length();
                
                if (content_len + formatted_len < remaining) {
                    std::memcpy(content_start + content_len, formatted.c_str(), formatted_len);
                    content_len += formatted_len;
                }
                value_index++;
            } else {
                // 添加文本部分
                size_t text_len = segment.text.length();
                if (content_len + text_len < remaining) {
                    std::memcpy(content_start + content_len, segment.text.c_str(), text_len);
                    content_len += text_len;
                }
            }
        }
        
        // 添加换行符
        if (content_len + 1 < remaining) {
            content_start[content_len] = '\n';
            content_len++;
        }
        
        return static_cast<size_t>(header_len) + content_len;
    }
    
    void expand_mapping(size_t needed_space) {
        // 扩展映射区域
        size_t new_size = total_size_ * 2;
        while (current_offset_ + needed_space >= new_size) {
            new_size *= 2;
        }
        
        // 取消当前映射
        munmap(mmap_ptr_, total_size_);
        
        // 扩展文件
        ftruncate(fd_, static_cast<off_t>(current_offset_ + new_size));
        
        // 重新映射
        mmap_ptr_ = static_cast<char*>(mmap(nullptr, new_size,
                                           PROT_READ | PROT_WRITE, MAP_SHARED,
                                           fd_, 0));
        if (mmap_ptr_ == MAP_FAILED) {
            throw std::runtime_error("Failed to expand memory mapping");
        }
        
        total_size_ = new_size;
        
        // 预热新的内存区域
        madvise(mmap_ptr_ + current_offset_, total_size_ - current_offset_, MADV_WILLNEED);
    }
};

// 线程本地格式化缓冲区定义
thread_local char MmapFileWriter::format_buffer_[MmapFileWriter::MAX_LOG_SIZE];

// ==================== 主Logger类 ====================

class Logger {
private:
    static constexpr size_t DOUBLE_BUFFER_SIZE = 10485760 * 2; 
    static constexpr size_t CACHE_LINE_SIZE = 64;
    
    // 双缓冲区
    DoubleBuffer<DOUBLE_BUFFER_SIZE> double_buffer_;
    
    // 后端处理
    std::unique_ptr<MmapFileWriter> writer_;
    std::thread backend_thread_;
    std::atomic<bool> shutdown_{false};
    
    // 统计信息
    std::atomic<uint64_t> messages_processed_{0};
    std::atomic<uint64_t> messages_dropped_{0};
    
    // 双重延时统计
    DualLatencyStats latency_stats_;
    
public:
    explicit Logger(const std::string& filename) : writer_(std::make_unique<MmapFileWriter>(filename)) {
        start_backend_thread();
    }
    
    ~Logger() {
        try {
            shutdown();
        } catch (...) {
            // Suppress exceptions in destructor
        }
    }
    
    // 禁用拷贝和移动
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    Logger(Logger&&) = delete;
    Logger& operator=(Logger&&) = delete;
    
    // ==================== 主要接口 ====================
    
    template<typename... Args>
    void log(LogLevel level, const std::string& format, Args&&... args) {
        // Check if shutting down
        if (shutdown_.load(std::memory_order_acquire)) {
            return;
        }
        
        // 测量端到端的完整日志操作CPU时钟周期
        uint64_t start_cycles = rdtsc();
        
        try {
            // 创建日志消息
            LogMessage msg;
            msg.level = level;
            msg.timestamp = std::chrono::high_resolution_clock::now();
            msg.thread_id = std::this_thread::get_id();
            
            // 解析格式字符串
            msg.segments = FormatParser::parse_format(format);
            
            // 存储参数值
            store_values(msg.values, std::forward<Args>(args)...);
            
            // 测量前端延时（到这里消息准备完成）
            uint64_t frontend_end_cycles = rdtsc();
            uint64_t frontend_elapsed = frontend_end_cycles - start_cycles;
            latency_stats_.frontend_stats.record_measurement(frontend_elapsed);
            
            // 写入双缓冲区
            bool write_success = double_buffer_.write_message(std::move(msg));
            
            // 测量端到端延时
            uint64_t end_cycles = rdtsc();
            uint64_t end_to_end_elapsed = end_cycles - start_cycles;
            latency_stats_.end_to_end_stats.record_measurement(end_to_end_elapsed);
            
            if (!write_success) {
                messages_dropped_.fetch_add(1, std::memory_order_relaxed);
            }
            
        } catch (...) {
            // 即使出现异常也记录时钟周期
            uint64_t end_cycles = rdtsc();
            uint64_t end_to_end_elapsed = end_cycles - start_cycles;
            latency_stats_.end_to_end_stats.record_measurement(end_to_end_elapsed);
            
            // Suppress exceptions in logging
            messages_dropped_.fetch_add(1, std::memory_order_relaxed);
        }
    }
    
    // 便利方法
    template<typename... Args>
    void debug(const std::string& format, Args&&... args) {
        log(LogLevel::DEBUG, format, std::forward<Args>(args)...);
    }
    
    template<typename... Args>
    void info(const std::string& format, Args&&... args) {
        log(LogLevel::INFO, format, std::forward<Args>(args)...);
    }
    
    template<typename... Args>
    void warn(const std::string& format, Args&&... args) {
        log(LogLevel::WARN, format, std::forward<Args>(args)...);
    }
    
    template<typename... Args>
    void error(const std::string& format, Args&&... args) {
        log(LogLevel::ERROR, format, std::forward<Args>(args)...);
    }
    
    template<typename... Args>
    void fatal(const std::string& format, Args&&... args) {
        log(LogLevel::FATAL, format, std::forward<Args>(args)...);
    }
    
    // 强制刷新
    void flush() {
        if (shutdown_.load(std::memory_order_acquire)) {
            return;
        }
        
        // 等待后端处理完成
        while (double_buffer_.get_active_buffer_size() > 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }
    
    // 获取统计信息
    uint64_t get_messages_processed() const {
        return messages_processed_.load(std::memory_order_relaxed);
    }
    
    uint64_t get_messages_dropped() const {
        return messages_dropped_.load(std::memory_order_relaxed);
    }
    
    // 获取延时统计信息
    const DualLatencyStats& get_latency_stats() const {
        return latency_stats_;
    }
    
    // 打印延时统计
    void print_latency_stats() const {
        latency_stats_.print_stats();
    }
    
    // 为了兼容性保留的方法
    double get_average_cycles_per_log() const {
        return latency_stats_.end_to_end_stats.get_average_cycles();
    }
    
    uint64_t get_min_cycles_per_log() const {
        return latency_stats_.end_to_end_stats.get_min_cycles();
    }
    
    uint64_t get_max_cycles_per_log() const {
        return latency_stats_.end_to_end_stats.get_max_cycles();
    }
    
    uint64_t get_total_log_calls() const {
        return latency_stats_.end_to_end_stats.get_total_calls();
    }
    
    void reset_rdtsc_stats() {
        latency_stats_.frontend_stats.reset();
        latency_stats_.end_to_end_stats.reset();
    }
    
    // 关闭Logger
    void shutdown() {
        if (shutdown_.exchange(true, std::memory_order_acq_rel)) {
            // Already shut down
            return;
        }
        
        try {
            flush();
            if (backend_thread_.joinable()) {
                backend_thread_.join();
            }
        } catch (...) {
            // Suppress exceptions during shutdown
        }
    }
    
private:
    // 启动后端线程
    void start_backend_thread() {
        backend_thread_ = std::thread([this] {
            backend_worker();
        });
    }
    
    // 存储参数值（递归展开）
    template<typename T>
    void store_values(std::vector<LogValue>& values, T&& value) {
        values.emplace_back(convert_value(std::forward<T>(value)));
    }
    
    template<typename T, typename... Args>
    void store_values(std::vector<LogValue>& values, T&& first, Args&&... rest) {
        values.emplace_back(convert_value(std::forward<T>(first)));
        store_values(values, std::forward<Args>(rest)...);
    }
    
    void store_values(std::vector<LogValue>&) {
        // 基础情况：无参数
    }
    
    // 值转换
    template<typename T>
    LogValue convert_value(T&& value) {
        using DecayT = std::decay_t<T>;
        
        if constexpr (std::is_convertible_v<DecayT, LogValue>) {
            return LogValue{std::forward<T>(value)};
        } else if constexpr (std::is_arithmetic_v<DecayT>) {
            return LogValue{value};
        } else if constexpr (std::is_convertible_v<DecayT, std::string>) {
            return LogValue{std::string(value)};
        } else {
            // 对于不支持的类型，转换为字符串
            return LogValue{std::string("unsupported_type")};
        }
    }
    
    // 后端工作线程 - 简化版本
    void backend_worker() {
        while (!shutdown_.load(std::memory_order_acquire)) {
            // 消费消息
            auto messages = double_buffer_.consume_messages();
            
            if (!messages.empty()) {
                try {
                    writer_->write_messages(messages);
                    messages_processed_.fetch_add(messages.size(), std::memory_order_relaxed);
                } catch (...) {
                    // 写入失败，记录丢弃的消息
                    messages_dropped_.fetch_add(messages.size(), std::memory_order_relaxed);
                }
            }
            
            // 尝试交换缓冲区（仅在消费完成后才会真正交换）
            double_buffer_.swap_buffers();
            
            // 简单的休眠策略
            if (messages.empty()) {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            } else {
                std::this_thread::yield();
            }
        }
        
        // 关闭时处理剩余消息
        for (int cleanup = 0; cleanup < 2; ++cleanup) {
            double_buffer_.swap_buffers();
            auto remaining_messages = double_buffer_.consume_messages();
            if (!remaining_messages.empty()) {
                try {
                    writer_->write_messages(remaining_messages);
                    messages_processed_.fetch_add(remaining_messages.size(), std::memory_order_relaxed);
                } catch (...) {
                    messages_dropped_.fetch_add(remaining_messages.size(), std::memory_order_relaxed);
                }
            }
        }
    }
};

// ==================== 全局Logger实例 ====================

class LoggerManager {
private:
    static std::unique_ptr<Logger> instance_;
    static std::mutex instance_mutex_;
    
public:
    static Logger& get_instance() {
        std::lock_guard<std::mutex> lock(instance_mutex_);
        if (!instance_) {
            instance_ = std::make_unique<Logger>("logf_output.log");
        }
        return *instance_;
    }
    
    static void initialize(const std::string& filename) {
        std::lock_guard<std::mutex> lock(instance_mutex_);
        instance_ = std::make_unique<Logger>(filename);
    }
    
    static void shutdown() {
        std::lock_guard<std::mutex> lock(instance_mutex_);
        if (instance_) {
            try {
                instance_->shutdown();
            } catch (...) {
                // Suppress exceptions during shutdown
            }
            instance_.reset();
        }
    }
};

// 静态成员定义
std::unique_ptr<Logger> LoggerManager::instance_;
std::mutex LoggerManager::instance_mutex_;

// ==================== 便利宏定义 ====================

#define LOGF_DEBUG(format, ...) LogF::LoggerManager::get_instance().debug(format, ##__VA_ARGS__)
#define LOGF_INFO(format, ...)  LogF::LoggerManager::get_instance().info(format, ##__VA_ARGS__)
#define LOGF_WARN(format, ...)  LogF::LoggerManager::get_instance().warn(format, ##__VA_ARGS__)
#define LOGF_ERROR(format, ...) LogF::LoggerManager::get_instance().error(format, ##__VA_ARGS__)
#define LOGF_FATAL(format, ...) LogF::LoggerManager::get_instance().fatal(format, ##__VA_ARGS__)

#define LOGF_INIT(filename) LogF::LoggerManager::initialize(filename)
#define LOGF_SHUTDOWN() LogF::LoggerManager::shutdown()
#define LOGF_FLUSH() LogF::LoggerManager::get_instance().flush()

} // namespace LogF