// SPDX-License-Identifier: AGPL-3.0-only
// skiff.wire.transport: POSIX AF_UNIX framed transport with SCM_RIGHTS fd
// passing and memfd-backed zero-copy shared memory regions for WireSurface.
module;

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

export module skiff.wire.transport;

import std;
export import skiff.wire.proto;

export namespace skiff::wire {

// RAII shared-memory buffer backed by memfd_create (or an imported fd received
// via SCM_RIGHTS). Holds all ring-buffer slots of a WireSurface in one mapping.
class ShmRegion {
public:
  ShmRegion() = default;
  ShmRegion(const ShmRegion &) = delete;
  ShmRegion &operator=(const ShmRegion &) = delete;

  ShmRegion(ShmRegion &&other) noexcept
      : fFd(std::exchange(other.fFd, -1)),
        fPtr(std::exchange(other.fPtr, nullptr)),
        fSize(std::exchange(other.fSize, 0)) {}

  ShmRegion &operator=(ShmRegion &&other) noexcept {
    if (this != &other) {
      reset();
      fFd = std::exchange(other.fFd, -1);
      fPtr = std::exchange(other.fPtr, nullptr);
      fSize = std::exchange(other.fSize, 0);
    }
    return *this;
  }

  ~ShmRegion() { reset(); }

  void reset() noexcept {
    if (fPtr != nullptr && fSize > 0) {
      ::munmap(fPtr, fSize);
    }
    if (fFd >= 0) {
      ::close(fFd);
    }
    fPtr = nullptr;
    fFd = -1;
    fSize = 0;
  }

  [[nodiscard]] static std::expected<ShmRegion, int> create(std::size_t sizeBytes, const char *name = "skiff-surface") noexcept {
    if (sizeBytes == 0) return std::unexpected(EINVAL);
    int fd = -1;
#if defined(__linux__)
    fd = ::memfd_create(name, MFD_CLOEXEC);
#endif
    if (fd < 0) return std::unexpected(errno);
    if (::ftruncate(fd, static_cast<off_t>(sizeBytes)) != 0) {
      const int err = errno;
      ::close(fd);
      return std::unexpected(err);
    }
    void *mapped = ::mmap(nullptr, sizeBytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
      const int err = errno;
      ::close(fd);
      return std::unexpected(err);
    }
    ShmRegion reg;
    reg.fFd = fd;
    reg.fPtr = static_cast<std::uint8_t *>(mapped);
    reg.fSize = sizeBytes;
    return reg;
  }

  // Takes ownership of `fd` (closes it on error or destruction).
  [[nodiscard]] static std::expected<ShmRegion, int> mapOwned(int fd, std::size_t sizeBytes, bool writable = false) noexcept {
    if (fd < 0 || sizeBytes == 0) {
      if (fd >= 0) ::close(fd);
      return std::unexpected(EINVAL);
    }
    const int prot = writable ? (PROT_READ | PROT_WRITE) : PROT_READ;
    void *mapped = ::mmap(nullptr, sizeBytes, prot, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
      const int err = errno;
      ::close(fd);
      return std::unexpected(err);
    }
    ShmRegion reg;
    reg.fFd = fd;
    reg.fPtr = static_cast<std::uint8_t *>(mapped);
    reg.fSize = sizeBytes;
    return reg;
  }

  // Duplicates the underlying fd for local in-process testing or forwarding.
  [[nodiscard]] int dupFd() const noexcept {
    if (fFd < 0) return -1;
    return ::fcntl(fFd, F_DUPFD_CLOEXEC, 0);
  }

  [[nodiscard]] int fd() const noexcept { return fFd; }
  [[nodiscard]] std::size_t size() const noexcept { return fSize; }
  [[nodiscard]] bool valid() const noexcept { return fPtr != nullptr && fFd >= 0; }
  [[nodiscard]] std::span<std::uint8_t> bytes() noexcept { return {fPtr, fSize}; }
  [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept { return {fPtr, fSize}; }

private:
  int fFd = -1;
  std::uint8_t *fPtr = nullptr;
  std::size_t fSize = 0;
};

struct WirePacket {
  std::vector<std::byte> payload;
  std::vector<int> fds;

  WirePacket() = default;
  WirePacket(const WirePacket &) = delete;
  WirePacket &operator=(const WirePacket &) = delete;

  WirePacket(WirePacket &&other) noexcept
      : payload(std::move(other.payload)), fds(std::move(other.fds)) {
    other.fds.clear();
  }

  WirePacket &operator=(WirePacket &&other) noexcept {
    if (this != &other) {
      closeFds();
      payload = std::move(other.payload);
      fds = std::move(other.fds);
      other.fds.clear();
    }
    return *this;
  }

  ~WirePacket() { closeFds(); }

  // Steals fd at index `i` (caller takes ownership).
  [[nodiscard]] int takeFd(std::size_t i) noexcept {
    if (i >= fds.size()) return -1;
    return std::exchange(fds[i], -1);
  }

  void closeFds() noexcept {
    for (int fd : fds) {
      if (fd >= 0) ::close(fd);
    }
    fds.clear();
  }
};

// Framed AF_UNIX SOCK_STREAM channel: [u32 LE payload_len][payload] + optional SCM_RIGHTS fds.
class UnixChannel {
public:
  static constexpr std::size_t kMaxFdsPerMsg = 8;
  static constexpr std::uint32_t kMaxFrameBytes = 16u << 20;

  UnixChannel() = default;
  explicit UnixChannel(int fd) noexcept : fFd(fd) {}
  UnixChannel(const UnixChannel &) = delete;
  UnixChannel &operator=(const UnixChannel &) = delete;

  UnixChannel(UnixChannel &&other) noexcept : fFd(std::exchange(other.fFd, -1)) {}
  UnixChannel &operator=(UnixChannel &&other) noexcept {
    if (this != &other) {
      close();
      fFd = std::exchange(other.fFd, -1);
    }
    return *this;
  }

  ~UnixChannel() { close(); }

  void close() noexcept {
    if (fFd >= 0) {
      ::close(fFd);
      fFd = -1;
    }
  }

  [[nodiscard]] bool valid() const noexcept { return fFd >= 0; }
  [[nodiscard]] int fd() const noexcept { return fFd; }

  [[nodiscard]] static std::expected<std::pair<UnixChannel, UnixChannel>, int> pair() noexcept {
    int sv[2] = {-1, -1};
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) {
      return std::unexpected(errno);
    }
    return std::pair<UnixChannel, UnixChannel>{UnixChannel(sv[0]), UnixChannel(sv[1])};
  }

  [[nodiscard]] static std::expected<UnixChannel, int> connectPath(std::string_view path) noexcept {
    ::sockaddr_un addr{};
    if (path.empty() || path.size() >= sizeof(addr.sun_path)) {
      return std::unexpected(EINVAL);
    }
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return std::unexpected(errno);
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.data(), path.size());
    addr.sun_path[path.size()] = '\0';
    if (::connect(fd, reinterpret_cast<const ::sockaddr *>(&addr), sizeof(addr)) != 0) {
      const int err = errno;
      ::close(fd);
      return std::unexpected(err);
    }
    return UnixChannel(fd);
  }

  [[nodiscard]] std::expected<void, int> send(
      std::span<const std::byte> payload, std::span<const int> fds = {}) noexcept {
    if (fFd < 0) return std::unexpected(EBADF);
    if (payload.size() > kMaxFrameBytes || fds.size() > kMaxFdsPerMsg) {
      return std::unexpected(EMSGSIZE);
    }

    const std::uint32_t len = static_cast<std::uint32_t>(payload.size());
    std::byte hdr[4]{
        static_cast<std::byte>(len & 0xFFu),
        static_cast<std::byte>((len >> 8) & 0xFFu),
        static_cast<std::byte>((len >> 16) & 0xFFu),
        static_cast<std::byte>((len >> 24) & 0xFFu),
    };

    // Send 4-byte length header (carrying any SCM_RIGHTS fds on the first sendmsg).
    std::size_t hdrSent = 0;
    bool sentAncillary = fds.empty();
    while (hdrSent < 4u) {
      ::iovec iov{};
      iov.iov_base = hdr + hdrSent;
      iov.iov_len = 4u - hdrSent;
      ::msghdr msg{};
      msg.msg_iov = &iov;
      msg.msg_iovlen = 1;

      alignas(::cmsghdr) std::byte cbuf[CMSG_SPACE(sizeof(int) * kMaxFdsPerMsg)]{};
      if (!sentAncillary) {
        msg.msg_control = cbuf;
        msg.msg_controllen = CMSG_SPACE(sizeof(int) * fds.size());
        ::cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
        cmsg->cmsg_level = SOL_SOCKET;
        cmsg->cmsg_type = SCM_RIGHTS;
        cmsg->cmsg_len = CMSG_LEN(sizeof(int) * fds.size());
        std::memcpy(CMSG_DATA(cmsg), fds.data(), sizeof(int) * fds.size());
      }

      const ssize_t n = ::sendmsg(fFd, &msg, MSG_NOSIGNAL);
      if (n < 0) {
        if (errno == EINTR) continue;
        return std::unexpected(errno);
      }
      if (n == 0) return std::unexpected(EPIPE);
      hdrSent += static_cast<std::size_t>(n);
      sentAncillary = true;
    }

    // Send payload bytes.
    std::size_t bodySent = 0;
    while (bodySent < payload.size()) {
      const ssize_t n = ::send(fFd, payload.data() + bodySent, payload.size() - bodySent, MSG_NOSIGNAL);
      if (n < 0) {
        if (errno == EINTR) continue;
        return std::unexpected(errno);
      }
      if (n == 0) return std::unexpected(EPIPE);
      bodySent += static_cast<std::size_t>(n);
    }
    return {};
  }

  // Returns std::nullopt on clean peer EOF.
  [[nodiscard]] std::expected<std::optional<WirePacket>, int> recv() {
    if (fFd < 0) return std::unexpected(EBADF);

    WirePacket pkt;
    std::byte hdr[4]{};
    std::size_t hdrGot = 0;
    while (hdrGot < 4u) {
      ::iovec iov{};
      iov.iov_base = hdr + hdrGot;
      iov.iov_len = 4u - hdrGot;
      ::msghdr msg{};
      msg.msg_iov = &iov;
      msg.msg_iovlen = 1;

      alignas(::cmsghdr) std::byte cbuf[CMSG_SPACE(sizeof(int) * kMaxFdsPerMsg)]{};
      msg.msg_control = cbuf;
      msg.msg_controllen = sizeof(cbuf);

      const ssize_t n = ::recvmsg(fFd, &msg, MSG_CMSG_CLOEXEC);
      if (n < 0) {
        if (errno == EINTR) continue;
        return std::unexpected(errno);
      }
      if (n == 0) {
        if (hdrGot == 0) return std::optional<WirePacket>{std::nullopt};
        return std::unexpected(ECONNRESET);
      }
      for (::cmsghdr *cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
        if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS) {
          const std::size_t dataLen = cmsg->cmsg_len - CMSG_LEN(0);
          const std::size_t count = dataLen / sizeof(int);
          for (std::size_t i = 0; i < count; ++i) {
            int fd = -1;
            std::memcpy(&fd, CMSG_DATA(cmsg) + i * sizeof(int), sizeof(int));
            if (fd >= 0) pkt.fds.push_back(fd);
          }
        }
      }
      hdrGot += static_cast<std::size_t>(n);
    }

    const std::uint32_t len =
        static_cast<std::uint32_t>(hdr[0]) |
        (static_cast<std::uint32_t>(hdr[1]) << 8) |
        (static_cast<std::uint32_t>(hdr[2]) << 16) |
        (static_cast<std::uint32_t>(hdr[3]) << 24);
    if (len > kMaxFrameBytes) return std::unexpected(EMSGSIZE);

    pkt.payload.resize(len);
    std::size_t bodyGot = 0;
    while (bodyGot < len) {
      const ssize_t n = ::recv(fFd, pkt.payload.data() + bodyGot, len - bodyGot, 0);
      if (n < 0) {
        if (errno == EINTR) continue;
        return std::unexpected(errno);
      }
      if (n == 0) return std::unexpected(ECONNRESET);
      bodyGot += static_cast<std::size_t>(n);
    }
    return std::optional<WirePacket>{std::move(pkt)};
  }

private:
  int fFd = -1;
};

class UnixListener {
public:
  UnixListener() = default;
  UnixListener(const UnixListener &) = delete;
  UnixListener &operator=(const UnixListener &) = delete;

  UnixListener(UnixListener &&other) noexcept
      : fFd(std::exchange(other.fFd, -1)), fPath(std::move(other.fPath)) {}

  UnixListener &operator=(UnixListener &&other) noexcept {
    if (this != &other) {
      close();
      fFd = std::exchange(other.fFd, -1);
      fPath = std::move(other.fPath);
    }
    return *this;
  }

  ~UnixListener() { close(); }

  void close() noexcept {
    if (fFd >= 0) {
      ::close(fFd);
      fFd = -1;
    }
    if (!fPath.empty()) {
      ::unlink(fPath.c_str());
      fPath.clear();
    }
  }

  [[nodiscard]] static std::expected<UnixListener, int> bind(std::string path, int backlog = 16) noexcept {
    ::sockaddr_un addr{};
    if (path.empty() || path.size() >= sizeof(addr.sun_path)) {
      return std::unexpected(EINVAL);
    }
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return std::unexpected(errno);
    ::unlink(path.c_str());
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.data(), path.size());
    addr.sun_path[path.size()] = '\0';
    if (::bind(fd, reinterpret_cast<const ::sockaddr *>(&addr), sizeof(addr)) != 0 ||
        ::listen(fd, backlog) != 0) {
      const int err = errno;
      ::close(fd);
      return std::unexpected(err);
    }
    UnixListener listener;
    listener.fFd = fd;
    listener.fPath = std::move(path);
    return listener;
  }

  [[nodiscard]] std::expected<UnixChannel, int> accept() const noexcept {
    if (fFd < 0) return std::unexpected(EBADF);
    for (;;) {
      int cfd = ::accept4(fFd, nullptr, nullptr, SOCK_CLOEXEC);
      if (cfd < 0) {
        if (errno == EINTR) continue;
        return std::unexpected(errno);
      }
      return UnixChannel(cfd);
    }
  }

  [[nodiscard]] int fd() const noexcept { return fFd; }
  [[nodiscard]] const std::string &path() const noexcept { return fPath; }

private:
  int fFd = -1;
  std::string fPath;
};

} // namespace skiff::wire
