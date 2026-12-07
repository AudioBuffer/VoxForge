// POSIX 实现：pipe + shm_open + mmap
#include "ipc.h"

#ifndef _WIN32
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cstring>

namespace vx {
namespace {

class PosixChannel : public IpcChannel {
public:
    ~PosixChannel() override { close(); }

    bool create(const std::string& name, size_t bytes, std::string& endpoint) override {
        name_ = (!name.empty() && name[0] == '/') ? name : ("/" + name);
        shm_unlink(name_.c_str());
        fd_ = shm_open(name_.c_str(), O_CREAT | O_RDWR, 0600);
        if (fd_ < 0) return false;
        if (ftruncate(fd_, (off_t)bytes) != 0) return false;
        base_ = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
        if (base_ == MAP_FAILED) { base_ = nullptr; return false; }
        size_ = bytes;
        endpoint = name_;
        return true;
    }

    bool attach(const std::string& endpoint, size_t expectedBytes) override {
        name_ = endpoint;
        fd_ = shm_open(name_.c_str(), O_RDWR, 0600);
        if (fd_ < 0) return false;
        base_ = mmap(nullptr, expectedBytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
        if (base_ == MAP_FAILED) { base_ = nullptr; return false; }
        size_ = expectedBytes;
        return true;
    }

    void* data() override { return base_; }
    size_t size() const override { return size_; }

    bool send(const std::string& text) override {
        if (cmdW_ < 0) return false;
        const uint32_t n = (uint32_t)text.size();
        if (write(cmdW_, &n, 4) != 4) return false;
        return write(cmdW_, text.data(), n) == (ssize_t)n;
    }

    bool receive(std::string& text, int timeoutMs) override {
        if (cmdR_ < 0) return false;
        (void)timeoutMs;
        uint32_t n = 0;
        if (read(cmdR_, &n, 4) != 4) return false;
        text.assign(n, '\0');
        return read(cmdR_, &text[0], n) == (ssize_t)n;
    }

    void close() override {
        if (base_) { munmap(base_, size_); base_ = nullptr; }
        if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
        if (!name_.empty()) { shm_unlink(name_.c_str()); name_.clear(); }
    }

private:
    std::string name_;
    int fd_ = -1, cmdR_ = -1, cmdW_ = -1;
    void* base_ = nullptr;
    size_t size_ = 0;
};

}  // namespace

IpcChannel* createIpcChannel() { return new PosixChannel(); }

}  // namespace vx
#endif
