#include "src/logF.h"
#include <iostream>

int main() {
    try {
        // 初始化LogF
        LogF::LoggerManager::initialize("test_logf.log");
        
        // 测试基本日志
        auto& logger = LogF::LoggerManager::get_instance();
        
        std::cout << "Testing basic string..." << std::endl;
        logger.info("Hello World!");
        
        std::cout << "Testing formatted message..." << std::endl;
        logger.info("Test message %d with value %f", 123, 3.14);
        
        std::cout << "Testing another format..." << std::endl;
        logger.info("Thread %d message %d: value=%f", 1, 100, 2.71828);
        
        // 强制刷新
        logger.flush();
        
        std::cout << "Messages processed: " << logger.get_messages_processed() << std::endl;
        std::cout << "Messages dropped: " << logger.get_messages_dropped() << std::endl;
        
        // 关闭
        LogF::LoggerManager::shutdown();
        
        std::cout << "Test completed successfully!" << std::endl;
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}