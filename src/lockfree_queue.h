#ifndef LOCKFREE_QUEUE_H
#define LOCKFREE_QUEUE_H

#include <atomic>
#include <memory>
#include <type_traits>

namespace LockFree {

// 多生产者单消费者无锁队列 (MPSC)
template<typename T>
class MPSCQueue {
private:
    struct Node {
        std::atomic<Node*> next{nullptr};
        T data;
        
        Node() = default;
        explicit Node(T&& item) : data(std::move(item)) {}
        explicit Node(const T& item) : data(item) {}
    };
    
    // 使用内存对齐优化缓存行
    alignas(64) std::atomic<Node*> head_;  // 消费者端
    alignas(64) std::atomic<Node*> tail_;  // 生产者端
    alignas(64) std::atomic<bool> shutdown_{false};
    
    // 预分配的虚拟节点，避免频繁内存分配
    Node* dummy_;

public:
    MPSCQueue() {
        dummy_ = new Node();
        head_.store(dummy_, std::memory_order_relaxed);
        tail_.store(dummy_, std::memory_order_relaxed);
    }
    
    ~MPSCQueue() {
        // 清理剩余节点
        while (Node* const old_head = head_.load(std::memory_order_relaxed)) {
            head_.store(old_head->next.load(std::memory_order_relaxed), std::memory_order_relaxed);
            delete old_head;
        }
    }
    
    // 禁止复制和移动
    MPSCQueue(const MPSCQueue&) = delete;
    MPSCQueue& operator=(const MPSCQueue&) = delete;
    MPSCQueue(MPSCQueue&&) = delete;
    MPSCQueue& operator=(MPSCQueue&&) = delete;
    
    // 生产者：推入元素 (多线程安全)
    void push(T&& item) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return;
        }
        
        Node* new_node = new Node(std::move(item));
        
        // 原子性地将新节点链接到队列尾部
        Node* prev_tail = tail_.exchange(new_node, std::memory_order_acq_rel);
        prev_tail->next.store(new_node, std::memory_order_release);
    }
    
    void push(const T& item) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return;
        }
        
        Node* new_node = new Node(item);
        
        // 原子性地将新节点链接到队列尾部
        Node* prev_tail = tail_.exchange(new_node, std::memory_order_acq_rel);
        prev_tail->next.store(new_node, std::memory_order_release);
    }
    
    // 消费者：弹出元素 (单线程)
    bool pop(T& result) {
        Node* head = head_.load(std::memory_order_relaxed);
        Node* next = head->next.load(std::memory_order_acquire);
        
        if (next == nullptr) {
            // 队列为空
            if (shutdown_.load(std::memory_order_acquire)) {
                return false; // 队列已关闭
            }
            return false; // 队列暂时为空，但未关闭
        }
        
        // 获取数据
        result = std::move(next->data);
        
        // 移动头指针
        head_.store(next, std::memory_order_relaxed);
        
        // 删除旧的头节点
        delete head;
        
        return true;
    }
    
    // 非阻塞检查是否为空
    bool empty() const {
        Node* head = head_.load(std::memory_order_acquire);
        Node* next = head->next.load(std::memory_order_acquire);
        return next == nullptr;
    }
    
    // 关闭队列
    void shutdown() {
        shutdown_.store(true, std::memory_order_release);
    }
    
    // 检查是否已关闭
    bool is_shutdown() const {
        return shutdown_.load(std::memory_order_acquire);
    }
    
    // 粗略的大小估计（仅用于监控，不保证精确）
    size_t approximate_size() const {
        size_t count = 0;
        Node* current = head_.load(std::memory_order_acquire);
        
        // 最多计算1000个节点，避免长时间遍历
        for (int i = 0; i < 1000 && current != nullptr; ++i) {
            current = current->next.load(std::memory_order_acquire);
            if (current != nullptr) {
                ++count;
            }
        }
        
        return count;
    }
};

// 单生产者单消费者无锁队列 (SPSC) - 性能更优
template<typename T>
class SPSCQueue {
private:
    struct Node {
        std::atomic<T*> data{nullptr};
        std::atomic<Node*> next{nullptr};
    };
    
    // 使用填充避免false sharing
    alignas(64) std::atomic<Node*> head_;
    alignas(64) std::atomic<Node*> tail_;
    alignas(64) std::atomic<bool> shutdown_{false};
    
    // 预分配节点池以减少内存分配
    static constexpr size_t POOL_SIZE = 1024;
    Node node_pool_[POOL_SIZE];
    alignas(64) std::atomic<size_t> pool_index_{0};

public:
    SPSCQueue() {
        // 初始化节点池
        for (size_t i = 0; i < POOL_SIZE - 1; ++i) {
            node_pool_[i].next.store(&node_pool_[i + 1], std::memory_order_relaxed);
        }
        node_pool_[POOL_SIZE - 1].next.store(nullptr, std::memory_order_relaxed);
        
        head_.store(&node_pool_[0], std::memory_order_relaxed);
        tail_.store(&node_pool_[0], std::memory_order_relaxed);
    }
    
    ~SPSCQueue() = default;
    
    // 禁止复制和移动
    SPSCQueue(const SPSCQueue&) = delete;
    SPSCQueue& operator=(const SPSCQueue&) = delete;
    SPSCQueue(SPSCQueue&&) = delete;
    SPSCQueue& operator=(SPSCQueue&&) = delete;
    
    // 分配新节点（从池中获取或新分配）
    Node* allocate_node() {
        size_t index = pool_index_.fetch_add(1, std::memory_order_relaxed);
        if (index < POOL_SIZE) {
            return &node_pool_[index];
        }
        return new Node(); // 池用完时回退到动态分配
    }
    
    // 生产者：推入元素
    void push(T&& item) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return;
        }
        
        Node* new_node = allocate_node();
        new_node->data.store(new T(std::move(item)), std::memory_order_relaxed);
        new_node->next.store(nullptr, std::memory_order_relaxed);
        
        Node* prev_tail = tail_.exchange(new_node, std::memory_order_acq_rel);
        prev_tail->next.store(new_node, std::memory_order_release);
    }
    
    void push(const T& item) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return;
        }
        
        Node* new_node = allocate_node();
        new_node->data.store(new T(item), std::memory_order_relaxed);
        new_node->next.store(nullptr, std::memory_order_relaxed);
        
        Node* prev_tail = tail_.exchange(new_node, std::memory_order_acq_rel);
        prev_tail->next.store(new_node, std::memory_order_release);
    }
    
    // 消费者：弹出元素
    bool pop(T& result) {
        Node* head = head_.load(std::memory_order_relaxed);
        Node* next = head->next.load(std::memory_order_acquire);
        
        if (next == nullptr) {
            if (shutdown_.load(std::memory_order_acquire)) {
                return false;
            }
            return false;
        }
        
        T* data = next->data.exchange(nullptr, std::memory_order_acquire);
        if (data != nullptr) {
            result = std::move(*data);
            delete data;
        }
        
        head_.store(next, std::memory_order_release);
        
        // 如果是动态分配的节点，需要删除
        if (head < &node_pool_[0] || head >= &node_pool_[POOL_SIZE]) {
            delete head;
        }
        
        return data != nullptr;
    }
    
    bool empty() const {
        Node* head = head_.load(std::memory_order_acquire);
        Node* next = head->next.load(std::memory_order_acquire);
        return next == nullptr;
    }
    
    void shutdown() {
        shutdown_.store(true, std::memory_order_release);
    }
    
    bool is_shutdown() const {
        return shutdown_.load(std::memory_order_acquire);
    }
};

} // namespace LockFree

#endif // LOCKFREE_QUEUE_H