#pragma once

#include "benchmark_framework.h"
#include "logF.h"
#include <chrono>
#include <string>

// LogF适配器，集成到基准测试框架
class LogFAdapter : public ILogger {
private:
    static bool initialized_;
    static std::string filename_;
    
public:
    LogFAdapter() = default;
    
    ~LogFAdapter() override {
        if (initialized_) {
            cleanup();
        }
    }
    
    // ILogger接口实现
    void initialize(const std::string& filename) override {
        if (!initialized_) {
            filename_ = filename;
            LogF::LoggerManager::initialize(filename);
            initialized_ = true;
        }
    }
    
    void shutdown() override {
        cleanup();
    }
    
    std::string get_name() const override {
        return "LogF";
    }
    
    void log_info(const std::string& message) override {
        if (initialized_) {
            LogF::LoggerManager::get_instance().info("%s", message.c_str());
        }
    }
    
    uint64_t get_messages_processed() const override {
        if (initialized_) {
            return LogF::LoggerManager::get_instance().get_messages_processed();
        }
        return 0;
    }
    
    uint64_t get_messages_dropped() const override {
        if (initialized_) {
            return LogF::LoggerManager::get_instance().get_messages_dropped();
        }
        return 0;
    }
    
    // 清理LogF
    static void cleanup() {
        if (initialized_) {
            LogF::LoggerManager::get_instance().flush();
            LogF::LoggerManager::shutdown();
            initialized_ = false;
        }
    }
    
    // 额外的便利方法（不是接口要求）
    static void log_debug(const std::string& message) {
        if (initialized_) {
            LogF::LoggerManager::get_instance().debug("%s", message.c_str());
        }
    }
    
    static void log_warn(const std::string& message) {
        if (initialized_) {
            LogF::LoggerManager::get_instance().warn("%s", message.c_str());
        }
    }
    
    static void log_error(const std::string& message) {
        if (initialized_) {
            LogF::LoggerManager::get_instance().error("%s", message.c_str());
        }
    }
    
    // 格式化日志方法
    template<typename... Args>
    static void log_info_fmt(const std::string& format, Args&&... args) {
        if (initialized_) {
            LogF::LoggerManager::get_instance().info(format, std::forward<Args>(args)...);
        }
    }
    
    template<typename... Args>
    static void log_debug_fmt(const std::string& format, Args&&... args) {
        if (initialized_) {
            LogF::LoggerManager::get_instance().debug(format, std::forward<Args>(args)...);
        }
    }
    
    template<typename... Args>
    static void log_warn_fmt(const std::string& format, Args&&... args) {
        if (initialized_) {
            LogF::LoggerManager::get_instance().warn(format, std::forward<Args>(args)...);
        }
    }
    
    template<typename... Args>
    static void log_error_fmt(const std::string& format, Args&&... args) {
        if (initialized_) {
            LogF::LoggerManager::get_instance().error(format, std::forward<Args>(args)...);
        }
    }
    
    // 强制刷新
    static void flush() {
        if (initialized_) {
            LogF::LoggerManager::get_instance().flush();
        }
    }
    
    // 基准测试专用方法
    static void benchmark_single_thread(int iterations) {
        if (!initialized_) return;
        
        static constexpr double PI_VALUE = 3.14159;
        auto start = std::chrono::high_resolution_clock::now();
        
        for (int i = 0; i < iterations; ++i) {
            LogF::LoggerManager::get_instance().info("Benchmark message %d with some data: %f", i, PI_VALUE);
        }
        
        // 确保所有消息都被处理
        LogF::LoggerManager::get_instance().flush();
        
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        static constexpr double MICROSECONDS_PER_SECOND = 1000000.0;
        std::cout << "LogF: " << iterations << " messages in " << duration.count() << " microseconds\n";
        std::cout << "LogF: " << std::fixed << std::setprecision(2)
                  << iterations * MICROSECONDS_PER_SECOND / static_cast<double>(duration.count()) 
                  << " messages/second\n";
        std::cout << "LogF: Processed " << LogF::LoggerManager::get_instance().get_messages_processed()
                  << " messages, Dropped " << LogF::LoggerManager::get_instance().get_messages_dropped() 
                  << " messages\n";
    }
    
    static void benchmark_multi_thread(int num_threads, int messages_per_thread) {
        if (!initialized_) return;
        
        static constexpr double E_VALUE = 2.71828;
        std::vector<std::thread> threads;
        threads.reserve(static_cast<size_t>(num_threads));
        
        auto start = std::chrono::high_resolution_clock::now();
        
        for (int t = 0; t < num_threads; ++t) {
            threads.emplace_back([messages_per_thread, t]() {
                for (int i = 0; i < messages_per_thread; ++i) {
                    LogF::LoggerManager::get_instance().info("Thread %d message %d: value=%f", t, i, E_VALUE);
                }
            });
        }
        
        for (auto& thread : threads) {
            thread.join();
        }
        
        // 确保所有消息都被处理
        LogF::LoggerManager::get_instance().flush();
        
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        int total_messages = num_threads * messages_per_thread;
        static constexpr double MICROSECONDS_PER_SECOND = 1000000.0;
        
        std::cout << "LogF Multi-thread: " << num_threads << " threads, " << messages_per_thread 
                  << " messages each, total " << total_messages << " messages in " 
                  << duration.count() << " microseconds\n";
        std::cout << "LogF Multi-thread: " << std::fixed << std::setprecision(2)
                  << total_messages * MICROSECONDS_PER_SECOND / static_cast<double>(duration.count()) 
                  << " messages/second\n";
        std::cout << "LogF Multi-thread: Processed " << LogF::LoggerManager::get_instance().get_messages_processed()
                  << " messages, Dropped " << LogF::LoggerManager::get_instance().get_messages_dropped() 
                  << " messages\n";
    }
};

// 静态成员定义
bool LogFAdapter::initialized_ = false;
std::string LogFAdapter::filename_;