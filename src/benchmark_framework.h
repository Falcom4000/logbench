#ifndef BENCHMARK_FRAMEWORK_H
#define BENCHMARK_FRAMEWORK_H

#include <chrono>
#include <string>
#include <vector>
#include <functional>
#include <iostream>
#include <iomanip>
#include <thread>

// RDTSC支持
namespace rdtsc {
    
#ifdef _MSC_VER
    #include <intrin.h>
    inline uint64_t read_tsc() {
        return __rdtsc();
    }
#elif defined(__GNUC__) || defined(__clang__)
    inline uint64_t read_tsc() {
        uint32_t lo, hi;
        __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
        return ((uint64_t)hi << 32) | lo;
    }
#else
    inline uint64_t read_tsc() {
        return 0; // Fallback for unsupported compilers
    }
#endif

    // 校准TSC频率（粗略估算）
    inline double calibrate_tsc_frequency() {
        const int calibration_time_ms = 100;
        
        auto start_time = std::chrono::high_resolution_clock::now();
        uint64_t start_tsc = read_tsc();
        
        std::this_thread::sleep_for(std::chrono::milliseconds(calibration_time_ms));
        
        auto end_time = std::chrono::high_resolution_clock::now();
        uint64_t end_tsc = read_tsc();
        
        auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end_time - start_time);
        
        return static_cast<double>(end_tsc - start_tsc) / duration.count();
    }

    // 将TSC cycles转换为纳秒
    inline double cycles_to_nanoseconds(uint64_t cycles, double tsc_frequency) {
        return cycles / tsc_frequency;
    }
}

// 通用日志接口
class ILogger {
public:
    virtual ~ILogger() = default;
    virtual void log_info(const std::string& message) = 0;
    virtual void initialize(const std::string& log_file) = 0;
    virtual void shutdown() = 0;
    virtual std::string get_name() const = 0;
    
    // 统计信息接口
    virtual uint64_t get_messages_processed() const { return 0; }
    virtual uint64_t get_messages_dropped() const { return 0; }
    virtual double get_drop_rate() const {
        uint64_t total = get_messages_processed() + get_messages_dropped();
        if (total == 0) return 0.0;
        return (static_cast<double>(get_messages_dropped()) / total) * 100.0;
    }
};

// 性能测试结果
struct BenchmarkResult {
    std::string logger_name;
    std::string test_name;
    int num_messages;
    int num_threads;
    
    // 时间测量
    double wall_time_ns;
    double wall_time_ms;
    double throughput_msg_per_sec;
    
    // TSC测量
    uint64_t tsc_cycles;
    double tsc_time_ns;
    double tsc_throughput_msg_per_sec;
    
    // 统计
    double avg_latency_ns_wall;
    double avg_latency_ns_tsc;
    
    // 丢失率统计
    uint64_t messages_processed = 0;
    uint64_t messages_dropped = 0;
    double drop_rate = 0.0;
};

// 性能测试框架
class BenchmarkFramework {
private:
    double tsc_frequency_;
    std::vector<BenchmarkResult> results_;
    
public:
    BenchmarkFramework() {
        std::cout << "Calibrating TSC frequency..." << std::endl;
        tsc_frequency_ = rdtsc::calibrate_tsc_frequency();
        std::cout << "TSC frequency: " << std::fixed << std::setprecision(2) 
                  << tsc_frequency_ << " cycles/ns" << std::endl << std::endl;
    }
    
    // 单线程基准测试
    BenchmarkResult benchmark_single_thread(ILogger& logger, int num_messages) {
        BenchmarkResult result;
        result.logger_name = logger.get_name();
        result.test_name = "Single Thread";
        result.num_messages = num_messages;
        result.num_threads = 1;
        
        // 预热
        for (int i = 0; i < 1000; ++i) {
            logger.log_info("warmup message " + std::to_string(i));
        }
        
        // 确保预热消息已处理
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        
        // 开始测量
        auto wall_start = std::chrono::high_resolution_clock::now();
        uint64_t tsc_start = rdtsc::read_tsc();
        
        for (int i = 0; i < num_messages; ++i) {
            logger.log_info("Benchmark message " + std::to_string(i) + " with some data");
        }
        
        uint64_t tsc_end = rdtsc::read_tsc();
        auto wall_end = std::chrono::high_resolution_clock::now();
        
        // 计算结果
        auto wall_duration = std::chrono::duration_cast<std::chrono::nanoseconds>(wall_end - wall_start);
        result.wall_time_ns = wall_duration.count();
        result.wall_time_ms = result.wall_time_ns / 1000000.0;
        result.throughput_msg_per_sec = (num_messages * 1000000000.0) / result.wall_time_ns;
        result.avg_latency_ns_wall = result.wall_time_ns / num_messages;
        
        result.tsc_cycles = tsc_end - tsc_start;
        result.tsc_time_ns = rdtsc::cycles_to_nanoseconds(result.tsc_cycles, tsc_frequency_);
        result.tsc_throughput_msg_per_sec = (num_messages * 1000000000.0) / result.tsc_time_ns;
        result.avg_latency_ns_tsc = result.tsc_time_ns / num_messages;
        
        results_.push_back(result);
        return result;
    }
    
    // 多线程基准测试
    BenchmarkResult benchmark_multi_thread(ILogger& logger, int num_threads, int messages_per_thread) {
        BenchmarkResult result;
        result.logger_name = logger.get_name();
        result.test_name = "Multi Thread (" + std::to_string(num_threads) + " threads)";
        result.num_messages = num_threads * messages_per_thread;
        result.num_threads = num_threads;
        
        std::vector<std::thread> threads;
        threads.reserve(num_threads);
        
        // 预热
        for (int i = 0; i < 100; ++i) {
            logger.log_info("warmup message " + std::to_string(i));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        
        // 开始测量
        auto wall_start = std::chrono::high_resolution_clock::now();
        uint64_t tsc_start = rdtsc::read_tsc();
        
        for (int t = 0; t < num_threads; ++t) {
            threads.emplace_back([&logger, t, messages_per_thread]() {
                for (int i = 0; i < messages_per_thread; ++i) {
                    logger.log_info("Thread " + std::to_string(t) + " message " + std::to_string(i));
                }
            });
        }
        
        for (auto& thread : threads) {
            thread.join();
        }
        
        uint64_t tsc_end = rdtsc::read_tsc();
        auto wall_end = std::chrono::high_resolution_clock::now();
        
        // 计算结果
        auto wall_duration = std::chrono::duration_cast<std::chrono::nanoseconds>(wall_end - wall_start);
        result.wall_time_ns = wall_duration.count();
        result.wall_time_ms = result.wall_time_ns / 1000000.0;
        result.throughput_msg_per_sec = (result.num_messages * 1000000000.0) / result.wall_time_ns;
        result.avg_latency_ns_wall = result.wall_time_ns / result.num_messages;
        
        result.tsc_cycles = tsc_end - tsc_start;
        result.tsc_time_ns = rdtsc::cycles_to_nanoseconds(result.tsc_cycles, tsc_frequency_);
        result.tsc_cycles /= result.num_messages;
        result.tsc_throughput_msg_per_sec = (result.num_messages * 1000000000.0) / result.tsc_time_ns;
        result.avg_latency_ns_tsc = result.tsc_time_ns / result.num_messages;
        
        // 收集统计信息
        result.messages_processed = logger.get_messages_processed();
        result.messages_dropped = logger.get_messages_dropped();
        result.drop_rate = logger.get_drop_rate();
        
        results_.push_back(result);
        return result;
    }
    
    // 打印单个结果
    void print_result(const BenchmarkResult& result) {
        std::cout << "=== " << result.logger_name << " ===\n";
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "吞吐量: " << result.throughput_msg_per_sec << " msg/sec\n";
        std::cout << "平均延时: " << result.avg_latency_ns_wall << " ns\n";
        std::cout << "丢失率: " << result.drop_rate << "%\n";
        std::cout << "CPU指令数: " << result.tsc_cycles << " cycles\n";
        std::cout << "\n";
    }
    
    // 打印所有结果
    void print_summary() {
        for (const auto& result : results_) {
            print_result(result);
        }
    }
    
    // 获取所有结果
    const std::vector<BenchmarkResult>& get_results() const {
        return results_;
    }
    
    // 清空结果
    void clear_results() {
        results_.clear();
    }
};

#endif // BENCHMARK_FRAMEWORK_H