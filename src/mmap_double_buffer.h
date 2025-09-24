#ifndef MMAP_DOUBLE_BUFFER_H
#define MMAP_DOUBLE_BUFFER_H

#include <atomic>
#include <memory>
#include <cstring>
#include <stdexcept>
#include <sys/mman.h>
#include <unistd.h>

namespace MmapDoubleBuffer {

// 使用mmap的高性能双缓冲区系统
template<typename T>
class MmapDoubleBufferQueue {
private:
    // 使用mmap分配的缓冲区结构
    struct MmapBuffer {
        T* data;                              // mmap分配的数据区域
        size_t capacity;                      // 容量
        alignas(64) std::atomic<size_t> write_pos{0};
        alignas(64) std::atomic<size_t> read_pos{0};
        
        explicit MmapBuffer(size_t cap) : capacity(cap) {
            // 使用mmap分配连续的大块内存
            size_t total_size = capacity * sizeof(T);
            data = static_cast<T*>(
                mmap(nullptr, total_size,
                     PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
            
            if (data == MAP_FAILED) {
                throw std::runtime_error("Failed to allocate mmap buffer");
            }
            
            // 预热内存页，避免运行时页错误
            for (size_t i = 0; i < capacity; ++i) {
                new (&data[i]) T();
            }
        }
        
        ~MmapBuffer() {
            if (data != MAP_FAILED) {
                // 调用析构函数
                for (size_t i = 0; i < capacity; ++i) {
                    data[i].~T();
                }
                munmap(data, capacity * sizeof(T));
            }
        }
        
        // 禁止复制和移动
        MmapBuffer(const MmapBuffer&) = delete;
        MmapBuffer& operator=(const MmapBuffer&) = delete;
        MmapBuffer(MmapBuffer&&) = delete;
        MmapBuffer& operator=(MmapBuffer&&) = delete;
        
        // 重置缓冲区
        void reset() {
            write_pos.store(0, std::memory_order_relaxed);
            read_pos.store(0, std::memory_order_relaxed);
        }
        
        // 检查是否有空间写入
        bool has_write_space() const {
            return write_pos.load(std::memory_order_acquire) < capacity;
        }
        
        // 检查是否有数据可读
        bool has_data_to_read() const {
            return read_pos.load(std::memory_order_acquire) < 
                   write_pos.load(std::memory_order_acquire);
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
    std::unique_ptr<MmapBuffer> buffer0_;
    std::unique_ptr<MmapBuffer> buffer1_;
    
    // 当前活跃的缓冲区索引 (0 或 1)
    alignas(64) std::atomic<int> active_write_buffer_{0};
    alignas(64) std::atomic<int> active_read_buffer_{1};
    
    // 交换标志和同步
    alignas(64) std::atomic<bool> swap_requested_{false};
    alignas(64) std::atomic<bool> swap_in_progress_{false};
    alignas(64) std::atomic<bool> shutdown_{false};
    
    // 性能统计
    std::atomic<uint64_t> total_writes_{0};
    std::atomic<uint64_t> total_reads_{0};
    std::atomic<uint64_t> swap_count_{0};
    
    const size_t buffer_capacity_;

public:
    explicit MmapDoubleBufferQueue(size_t buffer_capacity = 65536) 
        : buffer_capacity_(buffer_capacity) {
        buffer0_ = std::make_unique<MmapBuffer>(buffer_capacity);
        buffer1_ = std::make_unique<MmapBuffer>(buffer_capacity);
    }
    
    ~MmapDoubleBufferQueue() {
        shutdown();
    }
    
    // 禁止复制和移动
    MmapDoubleBufferQueue(const MmapDoubleBufferQueue&) = delete;
    MmapDoubleBufferQueue& operator=(const MmapDoubleBufferQueue&) = delete;
    MmapDoubleBufferQueue(MmapDoubleBufferQueue&&) = delete;
    MmapDoubleBufferQueue& operator=(MmapDoubleBufferQueue&&) = delete;
    
    // 获取当前写缓冲区
    MmapBuffer* get_write_buffer() {
        int buffer_idx = active_write_buffer_.load(std::memory_order_acquire);
        return buffer_idx == 0 ? buffer0_.get() : buffer1_.get();
    }
    
    const MmapBuffer* get_write_buffer() const {
        int buffer_idx = active_write_buffer_.load(std::memory_order_acquire);
        return buffer_idx == 0 ? buffer0_.get() : buffer1_.get();
    }
    
    // 获取当前读缓冲区
    MmapBuffer* get_read_buffer() {
        int buffer_idx = active_read_buffer_.load(std::memory_order_acquire);
        return buffer_idx == 0 ? buffer0_.get() : buffer1_.get();
    }
    
    const MmapBuffer* get_read_buffer() const {
        int buffer_idx = active_read_buffer_.load(std::memory_order_acquire);
        return buffer_idx == 0 ? buffer0_.get() : buffer1_.get();
    }
    
    // 生产者：写入数据
    bool push(T&& item) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return false;
        }
        
        MmapBuffer* write_buf = get_write_buffer();
        
        // 检查是否有空间
        size_t pos = write_buf->write_pos.load(std::memory_order_acquire);
        if (pos >= write_buf->capacity) {
            // 缓冲区满，请求交换
            request_swap();
            return false; // 这次写入失败，但已请求交换
        }
        
        // 尝试原子性地获取写入位置
        while (true) {
            if (write_buf->write_pos.compare_exchange_weak(
                pos, pos + 1, std::memory_order_acq_rel)) {
                // 成功获取位置，直接在mmap内存中写入数据（零拷贝）
                write_buf->data[pos] = std::move(item);
                total_writes_.fetch_add(1, std::memory_order_relaxed);
                return true;
            }
            
            // 位置被其他线程占用，重新检查
            if (pos >= write_buf->capacity) {
                request_swap();
                return false;
            }
        }
    }
    
    bool push(const T& item) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return false;
        }
        
        MmapBuffer* write_buf = get_write_buffer();
        
        size_t pos = write_buf->write_pos.load(std::memory_order_acquire);
        if (pos >= write_buf->capacity) {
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
            
            if (pos >= write_buf->capacity) {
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
        
        MmapBuffer* read_buf = get_read_buffer();
        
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
        
        // 从mmap内存中直接读取数据（零拷贝）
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
        if (!swap_requested_.load(std::memory_order_acquire)) {
            return false;
        }
        
        // 使用原子标志避免并发交换
        bool expected = false;
        if (!swap_in_progress_.compare_exchange_strong(expected, true, 
                                                      std::memory_order_acq_rel)) {
            return false; // 已经在交换中
        }
        
        // 执行缓冲区交换
        int old_write = active_write_buffer_.load(std::memory_order_acquire);
        int old_read = active_read_buffer_.load(std::memory_order_acquire);
        
        // 原子交换
        active_read_buffer_.store(old_write, std::memory_order_release);
        active_write_buffer_.store(old_read, std::memory_order_release);
        
        // 重置新的写缓冲区
        MmapBuffer* new_write_buf = (old_read == 0) ? buffer0_.get() : buffer1_.get();
        new_write_buf->reset();
        
        swap_count_.fetch_add(1, std::memory_order_relaxed);
        swap_requested_.store(false, std::memory_order_release);
        swap_in_progress_.store(false, std::memory_order_release);
        
        return true;
    }
    
    // 关闭时的最终读取
    bool try_final_read(T& result) {
        MmapBuffer* read_buf = get_read_buffer();
        
        if (read_buf->has_data_to_read()) {
            size_t pos = read_buf->read_pos.fetch_add(1, std::memory_order_acq_rel);
            if (pos < read_buf->written_count()) {
                result = std::move(read_buf->data[pos]);
                total_reads_.fetch_add(1, std::memory_order_relaxed);
                return true;
            }
            read_buf->read_pos.fetch_sub(1, std::memory_order_acq_rel);
        }
        
        // 检查另一个缓冲区
        MmapBuffer* write_buf = get_write_buffer();
        if (write_buf->has_data_to_read()) {
            size_t pos = write_buf->read_pos.fetch_add(1, std::memory_order_acq_rel);
            if (pos < write_buf->written_count()) {
                result = std::move(write_buf->data[pos]);
                total_reads_.fetch_add(1, std::memory_order_relaxed);
                return true;
            }
            write_buf->read_pos.fetch_sub(1, std::memory_order_acq_rel);
        }
        
        return false;
    }
    
    // 关闭队列
    void shutdown() {
        shutdown_.store(true, std::memory_order_release);
    }
    
    // 性能统计
    uint64_t get_total_writes() const {
        return total_writes_.load(std::memory_order_acquire);
    }
    
    uint64_t get_total_reads() const {
        return total_reads_.load(std::memory_order_acquire);
    }
    
    uint64_t get_swap_count() const {
        return swap_count_.load(std::memory_order_acquire);
    }
    
    size_t get_write_buffer_usage() const {
        return get_write_buffer()->written_count();
    }
    
    size_t get_read_buffer_usage() const {
        return get_read_buffer()->written_count() - get_read_buffer()->read_count();
    }
    
    size_t capacity() const {
        return buffer_capacity_;
    }
};

} // namespace MmapDoubleBuffer

#endif // MMAP_DOUBLE_BUFFER_H