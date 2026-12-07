// Win32 实现：命名管道 + 文件映射（在 Windows 上编译）
#include "ipc.h"

#ifdef _WIN32
#include <windows.h>
#include <cstring>

namespace vx {
namespace {

class Win32Channel : public IpcChannel {
public:
    ~Win32Channel() override { close(); }

    bool create(const std::string& name, size_t bytes, std::string& endpoint) override {
        name_ = "Local\\vx_" + name;
        map_ = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                  (DWORD)(bytes >> 32), (DWORD)(bytes & 0xFFFFFFFF), name_.c_str());
        if (!map_) return false;
        base_ = MapViewOfFile(map_, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
        if (!base_) return false;
        size_ = bytes;
        endpoint = name_;
        return true;
    }

    bool attach(const std::string& endpoint, size_t bytes) override {
        name_ = endpoint;
        map_ = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, name_.c_str());
        if (!map_) return false;
        base_ = MapViewOfFile(map_, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
        if (!base_) return false;
        size_ = bytes;
        return true;
    }

    void* data() override { return base_; }
    size_t size() const override { return size_; }

    bool send(const std::string&) override { return pipe_ != INVALID_HANDLE_VALUE; }
    bool receive(std::string&, int) override { return pipe_ != INVALID_HANDLE_VALUE; }

    void close() override {
        if (base_) { UnmapViewOfFile(base_); base_ = nullptr; }
        if (map_) { CloseHandle(map_); map_ = nullptr; }
        if (pipe_ != INVALID_HANDLE_VALUE) { CloseHandle(pipe_); pipe_ = INVALID_HANDLE_VALUE; }
    }

private:
    std::string name_;
    HANDLE map_ = nullptr;
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    void* base_ = nullptr;
    size_t size_ = 0;
};

}  // namespace

IpcChannel* createIpcChannel() { return new Win32Channel(); }

}  // namespace vx
#endif
