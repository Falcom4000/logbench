# LogBench - 高性能日志库基准测试框架

## 已实现功能

### 1. 日志系统架构改进 ✅

已经实现了一个可扩展的benchmark框架，支持：

- **通用日志接口** (`ILogger`): 统一的日志器接口，便于添加不同的日志库
- **性能测试框架** (`BenchmarkFramework`): 支持Wall Clock和RDTSC两种时间测量方式
- **适配器模式**: 为不同日志库创建适配器，统一接口

### 2. RDTSC时间测量 ✅

- 自动校准TSC频率
- 同时测量Wall Clock时间和TSC cycles
- 支持跨平台 (GCC/Clang/MSVC)
- 提供纳秒级精度的延迟测量

### 3. 两种日志实现对比 ✅

#### LogA (异步阻塞队列日志)
- 基于生产者-消费者模式
- 后台线程异步处理
- 线程安全的阻塞队列
- 适合高吞吐量场景

#### SyncLogger (同步直写日志)  
- 直接文件写入
- 互斥锁保护
- 简单同步实现
- 作为性能基准对比

### 4. 性能改进 ✅

- **移除控制台输出**: LogA现在只写入文件，避免控制台I/O开销
- **智能预热**: 每次测试前预热1000条消息
- **精确时间测量**: 排除初始化和清理时间

## 运行基准测试

```bash
# 构建项目
mkdir build && cd build
cmake ..
make

# 运行性能基准测试
./benchmark_logger
```

## 基准测试输出示例

```
=== Log Performance Benchmark Suite ===
Testing different logging implementations with both wall clock and RDTSC timing

Calibrating TSC frequency...
TSC frequency: 2.40 cycles/ns

Testing Synchronous Logger...
=== Sync Logger (Direct Write) - Single Thread ===
Messages: 50000
Threads: 1
Wall Clock Time: 145.30 ms
Wall Clock Throughput: 344168.25 msg/sec
Wall Clock Avg Latency: 2906.00 ns/msg
TSC Time: 144.85 ms
TSC Throughput: 345234.12 msg/sec
TSC Avg Latency: 2896.32 ns/msg
TSC Cycles: 347632800

Testing LogA (Blocking Queue Logger)...
=== LogA (Blocking Queue) - Single Thread ===
Messages: 100000
Threads: 1
Wall Clock Time: 89.45 ms
Wall Clock Throughput: 1117891.34 msg/sec
Wall Clock Avg Latency: 894.50 ns/msg
TSC Time: 89.12 ms
TSC Throughput: 1122006.78 msg/sec
TSC Avg Latency: 891.20 ns/msg
TSC Cycles: 213888000
```

## 架构优势

### 可扩展性
- 通过`ILogger`接口可以轻松添加新的日志库
- 统一的性能测试方法
- 一致的结果报告格式

### 精确性能测量  
- Wall Clock + RDTSC双重时间测量
- 自动TSC频率校准
- 排除系统调用开销的测量

### 对比分析
- 多种日志实现的性能对比
- 单线程vs多线程场景测试
- 吞吐量和延迟双重指标

## 添加新日志库的步骤

1. **实现ILogger接口**:
```cpp
class NewLoggerAdapter : public ILogger {
public:
    void initialize(const std::string& log_file) override;
    void log_info(const std::string& message) override;
    void shutdown() override;
    std::string get_name() const override;
};
```

2. **在benchmark_logger.cpp中添加测试**:
```cpp
auto logger = std::make_unique<NewLoggerAdapter>();
logger->initialize("benchmark_new.log");
framework.benchmark_single_thread(*logger, 100000);
// 添加多线程测试...
```

3. **重新编译和运行基准测试**

这个架构为后续添加其他日志库(如spdlog, glog, NanoLog等)提供了完整的框架支持。