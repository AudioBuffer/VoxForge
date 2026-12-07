// 跨平台 IPC 通道（SPDA 的前后端边界）
//
// POSIX: fork + pipe + shm_open/mmap
// Win32: CreateProcess + 命名管道 + CreateFileMapping
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vx {

// 环形缓冲描述（两端共享）
struct RingDesc {
    uint32_t sampleRate = 44100;
    uint32_t channels = 1;
    uint32_t capacityFrames = 0;   // 环形容量（帧）
    uint32_t writePos = 0;
    uint32_t readPos = 0;
    uint32_t overflow = 0;
};

class IpcChannel {
public:
    virtual ~IpcChannel() = default;

    // 服务端：创建共享区并导出名字
    virtual bool create(const std::string& name, size_t bytes, std::string& endpoint) = 0;
    // 客户端：按 endpoint 连接
    virtual bool attach(const std::string& endpoint, size_t expectedBytes) = 0;
    virtual void* data() = 0;
    virtual size_t size() const = 0;
    // 命令通道（文本）
    virtual bool send(const std::string& text) = 0;
    virtual bool receive(std::string& text, int timeoutMs) = 0;
    virtual void close() = 0;
};

// 工厂：返回当前平台的实现
IpcChannel* createIpcChannel();

}  // namespace vx
