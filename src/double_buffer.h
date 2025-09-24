#ifndef DOUBLE_BUFFER_H
#define DOUBLE_BUFFER_H

#include <atomic>
#include <vector>
#include <memory>
#include <cstring>

namespace DoubleBuffer {

// 高性能双缓冲区系统
template<typename T>
class DoubleBufferQueue {
private:
    // 缓冲区结构
    struct Buffer {
        std::vector<T> data;
        std::atomic<size_t> write_pos{0};
        std::atomic<size_t> read_pos{0};
        
        explicit Buffer(size_t capacity) : data(capacity) {}
        
        // 重置缓冲区
        void reset() {
            write_pos.store(0, std::memory_order_relaxed);
            read_pos.store(0, std::memory_order_relaxed);
        }
        
        // 检查是否有空间写入
        bool has_write_space() const {
            return write_pos.load(std::memory_order_acquire) < data.size();
        }
        
        // 检查是否有数据可读
        bool has_data_to_read() const {
            return read_pos.load(std::memory_order_acquire) < write_pos.load(std::memory_order_acquire);
        }
        
        // 获取已写入的数据量
        size_t written_count() const {
            return write_pos.load(std::memory_order_acquire);
        }
        
        // 获取已读取的数据量
        size_t read_count() const {
            return read_pos.load(std::memory_order_acquire);
        }
    };
    
    // 双缓冲区
    std::unique_ptr<Buffer> buffer0_;
    std::unique_ptr<Buffer> buffer1_;
    
    // 当前活跃的缓冲区索引 (0 或 1)
    std::atomic<int> active_write_buffer_{0};
    std::atomic<int> active_read_buffer_{1};
    
    // 交换标志和同步
    std::atomic<bool> swap_requested_{false};
    std::atomic<bool> swap_in_progress_{false};
    std::atomic<bool> shutdown_{false};
    
    // 性能统计
    std::atomic<uint64_t> total_writes_{0};
    std::atomic<uint64_t> total_reads_{0};
    std::atomic<uint64_t> swap_count_{0};
    
    const size_t buffer_capacity_;

public:
    explicit DoubleBufferQueue(size_t buffer_capacity = 65536) 
        : buffer_capacity_(buffer_capacity) {
        buffer0_ = std::make_unique<Buffer>(buffer_capacity);
        buffer1_ = std::make_unique<Buffer>(buffer_capacity);
    }
    
    ~DoubleBufferQueue() {
        shutdown();
    }
    
    // 禁止复制和移动
    DoubleBufferQueue(const DoubleBufferQueue&) = delete;
    DoubleBufferQueue& operator=(const DoubleBufferQueue&) = delete;
    DoubleBufferQueue(DoubleBufferQueue&&) = delete;
    DoubleBufferQueue& operator=(DoubleBufferQueue&&) = delete;
    
    // 获取当前写缓冲区
    Buffer* get_write_buffer() {
        int buffer_idx = active_write_buffer_.load(std::memory_order_acquire);
        return buffer_idx == 0 ? buffer0_.get() : buffer1_.get();
    }
    
    // 获取当前读缓冲区
    Buffer* get_read_buffer() {
        int buffer_idx = active_read_buffer_.load(std::memory_order_acquire);
        return buffer_idx == 0 ? buffer0_.get() : buffer1_.get();
    }
    
    // 生产者：写入数据
    bool push(T&& item) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return false;
        }
        
        Buffer* write_buf = get_write_buffer();
        
        // 检查是否有空间
        size_t pos = write_buf->write_pos.load(std::memory_order_acquire);
        if (pos >= write_buf->data.size()) {
            // 缓冲区满，请求交换
            request_swap();
            return false; // 这次写入失败，但已请求交换
        }
        
        // 尝试原子性地获取写入位置
        while (true) {
            if (write_buf->write_pos.compare_exchange_weak(
                pos, pos + 1, std::memory_order_acq_rel)) {
                // 成功获取位置，写入数据
                write_buf->data[pos] = std::move(item);
                total_writes_.fetch_add(1, std::memory_order_relaxed);
                return true;
            }
            
            // 位置被其他线程占用，重新检查
            if (pos >= write_buf->data.size()) {
                request_swap();
                return false;
            }
        }
    }
    
    bool push(const T& item) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return false;
        }
        
        Buffer* write_buf = get_write_buffer();
        
        size_t pos = write_buf->write_pos.load(std::memory_order_acquire);
        if (pos >= write_buf->data.size()) {
            request_swap();
            return false;
        }
        
        while (true) {
            if (write_buf->write_pos.compare_exchange_weak(
                pos, pos + 1, std::memory_order_acq_rel)) {
                write_buf->data[pos] = item;
                total_writes_.fetch_add(1, std::memory_order_relaxed);
                return true;
            }
            
            if (pos >= write_buf->data.size()) {
                request_swap();
                return false;
            }
        }
    }
    
    // 消费者：读取数据
    bool pop(T& result) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return try_final_read(result);
        }
        
        Buffer* read_buf = get_read_buffer();
        
        // 检查是否有数据
        if (!read_buf->has_data_to_read()) {
            // 没有数据，尝试交换缓冲区
            if (try_swap()) {
                read_buf = get_read_buffer();
            }
            
            if (!read_buf->has_data_to_read()) {
                return false; // 确实没有数据
            }
        }
        
        // 读取数据
        size_t pos = read_buf->read_pos.fetch_add(1, std::memory_order_acq_rel);
        if (pos < read_buf->written_count()) {
            result = std::move(read_buf->data[pos]);
            total_reads_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        
        // 读取位置超出已写入数据，撤销读取位置
        read_buf->read_pos.fetch_sub(1, std::memory_order_acq_rel);
        return false;
    }
    
    // 请求交换缓冲区
    void request_swap() {
        swap_requested_.store(true, std::memory_order_release);
    }
    
    // 尝试交换缓冲区（由消费者调用）
    bool try_swap() {
        // 检查是否有交换请求或当前读缓冲区已读完
        Buffer* read_buf = get_read_buffer();
        bool should_swap = swap_requested_.load(std::memory_order_acquire) ||
                          !read_buf->has_data_to_read();
        
        if (!should_swap) {
            return false;
        }
        
        // 使用原子操作防止并发交换
        bool expected = false;
        if (!swap_in_progress_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            return false; // 交换正在进行中
        }
        
        // 执行交换
        int current_write = active_write_buffer_.load(std::memory_order_acquire);
        int current_read = active_read_buffer_.load(std::memory_order_acquire);
        
        // 获取要交换的缓冲区
        Buffer* old_read_buf = (current_read == 0) ? buffer0_.get() : buffer1_.get();
        Buffer* old_write_buf = (current_write == 0) ? buffer0_.get() : buffer1_.get();
        
        // 只有在写缓冲区有数据时才交换
        if (old_write_buf->written_count() > 0) {
            // 重置即将成为读缓冲区的旧写缓冲区的读位置
            // 交换缓冲区角色
            active_read_buffer_.store(current_write, std::memory_order_release);
            active_write_buffer_.store(current_read, std::memory_order_release);
            
            // 重置新的写缓冲区
            old_read_buf->reset();
            
            swap_count_.fetch_add(1, std::memory_order_relaxed);
            swap_requested_.store(false, std::memory_order_release);
            swap_in_progress_.store(false, std::memory_order_release);
            return true;
        }
        
        swap_in_progress_.store(false, std::memory_order_release);
        return false;
    }
    
    // 关闭系统
    void shutdown() {
        shutdown_.store(true, std::memory_order_release);
    }
    
    // 最终读取（关闭时）
    bool try_final_read(T& result) {
        // 尝试从两个缓冲区读取剩余数据
        Buffer* buffers[2] = {buffer0_.get(), buffer1_.get()};
        
        for (int i = 0; i < 2; ++i) {
            Buffer* buf = buffers[i];
            if (buf->has_data_to_read()) {
                size_t pos = buf->read_pos.fetch_add(1, std::memory_order_acq_rel);
                if (pos < buf->written_count()) {
                    result = std::move(buf->data[pos]);
                    total_reads_.fetch_add(1, std::memory_order_relaxed);
                    return true;
                }
                buf->read_pos.fetch_sub(1, std::memory_order_acq_rel);
            }
        }
        
        return false;
    }
    
    // 性能统计
    uint64_t get_total_writes() const {
        return total_writes_.load(std::memory_order_relaxed);
    }
    
    uint64_t get_total_reads() const {
        return total_reads_.load(std::memory_order_relaxed);
    }
    
    uint64_t get_swap_count() const {
        return swap_count_.load(std::memory_order_relaxed);
    }
    
    // 获取缓冲区状态
    size_t get_write_buffer_usage() const {
        Buffer* write_buf = const_cast<DoubleBufferQueue*>(this)->get_write_buffer();
        return write_buf->written_count();
    }
    
    size_t get_read_buffer_usage() const {
        Buffer* read_buf = const_cast<DoubleBufferQueue*>(this)->get_read_buffer();
        return read_buf->written_count() - read_buf->read_count();
    }
    
    bool is_shutdown() const {
        return shutdown_.load(std::memory_order_acquire);
    }
};

} // namespace DoubleBuffer

#endif // DOUBLE_BUFFER_H