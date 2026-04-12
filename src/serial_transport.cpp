#include "serial_transport.hpp"
#include "message.hpp"
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <cstring>
#include <cerrno>
#include <stdexcept>

namespace commframe {

// ─────────────────────────────────────────────
//  Serial framing on the wire:
//
//   [4 bytes: MAGIC 0xCFBA5E00]
//   [4 bytes: payload length (LE)]
//   [N bytes: serialised Message (header+payload)]
//
// ─────────────────────────────────────────────

static constexpr uint32_t SERIAL_MAGIC = 0xCFBA5E00u;
static constexpr size_t   FRAME_OVERHEAD = 8; // magic(4) + len(4)

SerialTransport::SerialTransport(SerialConfig cfg)
    : cfg_(std::move(cfg)) {}

SerialTransport::~SerialTransport() { close(); }

// ─────────────────────────────────────────────
Error SerialTransport::open() {
    if (open_) return Error::OK;

    fd_ = ::open(cfg_.device.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd_ < 0) return Error::IO_ERROR;

    Error e = apply_termios();
    if (e != Error::OK) { ::close(fd_); fd_ = -1; return e; }

    // Flush
    tcflush(fd_, TCIOFLUSH);
    open_ = true;
    return Error::OK;
}

Error SerialTransport::apply_termios() {
    termios tty{};
    if (tcgetattr(fd_, &tty) != 0) return Error::IO_ERROR;

    // Map our enum → POSIX speed constant
    speed_t baud = B115200;
    switch (cfg_.baud) {
        case BaudRate::BD9600:   baud = B9600;   break;
        case BaudRate::BD19200:  baud = B19200;  break;
        case BaudRate::BD38400:  baud = B38400;  break;
        case BaudRate::BD57600:  baud = B57600;  break;
        case BaudRate::BD115200: baud = B115200; break;
        case BaudRate::BD230400: baud = B230400; break;
        case BaudRate::BD460800: baud = B460800; break;
        case BaudRate::BD921600: baud = B921600; break;
        default:                 baud = B115200; break;
    }
    cfsetispeed(&tty, baud);
    cfsetospeed(&tty, baud);

    // Raw mode
    cfmakeraw(&tty);

    // Data bits
    tty.c_cflag &= ~CSIZE;
    switch (cfg_.data_bits) {
        case DataBits::D5: tty.c_cflag |= CS5; break;
        case DataBits::D6: tty.c_cflag |= CS6; break;
        case DataBits::D7: tty.c_cflag |= CS7; break;
        default:           tty.c_cflag |= CS8; break;
    }

    // Stop bits
    if (cfg_.stop_bits == StopBits::TWO)
        tty.c_cflag |= CSTOPB;
    else
        tty.c_cflag &= ~CSTOPB;

    // Parity
    if (cfg_.parity == Parity::NONE) {
        tty.c_cflag &= ~PARENB;
    } else {
        tty.c_cflag |= PARENB;
        if (cfg_.parity == Parity::ODD)
            tty.c_cflag |= PARODD;
        else
            tty.c_cflag &= ~PARODD;
    }

    // Flow control
    if (cfg_.rtscts)
        tty.c_cflag |= CRTSCTS;
    else
        tty.c_cflag &= ~CRTSCTS;

    if (cfg_.xonxoff) {
        tty.c_iflag |= (IXON | IXOFF | IXANY);
    } else {
        tty.c_iflag &= ~(IXON | IXOFF | IXANY);
    }

    // Enable receiver, local mode
    tty.c_cflag |= (CREAD | CLOCAL);

    // VMIN / VTIME
    tty.c_cc[VMIN]  = static_cast<uint8_t>(cfg_.vmin);
    tty.c_cc[VTIME] = static_cast<uint8_t>(cfg_.vtime);

    if (tcsetattr(fd_, TCSANOW, &tty) != 0)
        return Error::IO_ERROR;

    return Error::OK;
}

Error SerialTransport::close() {
    if (!open_) return Error::OK;
    tcdrain(fd_);
    ::close(fd_);
    fd_   = -1;
    open_ = false;
    rx_buf_.clear();
    return Error::OK;
}

bool SerialTransport::is_open() const { return open_; }

// ─────────────────────────────────────────────
Error SerialTransport::write_all(const uint8_t* buf, size_t len) {
    size_t written = 0;
    while (written < len) {
        ssize_t n = ::write(fd_, buf + written, len - written);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                pollfd pf{ fd_, POLLOUT, 0 };
                ::poll(&pf, 1, 100);
                continue;
            }
            return Error::IO_ERROR;
        }
        written += n;
    }
    return Error::OK;
}

Error SerialTransport::send(const Message& msg) {
    if (!open_) return Error::NOT_CONNECTED;

    Bytes payload = msg.serialize();
    uint32_t plen = static_cast<uint32_t>(payload.size());

    // Frame header
    uint8_t frame_hdr[8];
    std::memcpy(frame_hdr,     &SERIAL_MAGIC, 4);
    std::memcpy(frame_hdr + 4, &plen,         4);

    Error e = write_all(frame_hdr, 8);
    if (e != Error::OK) return e;
    return write_all(payload.data(), payload.size());
}

// ─────────────────────────────────────────────
ssize_t SerialTransport::read_available(uint8_t* buf, size_t max,
                                         int timeout_ms) {
    pollfd pf{ fd_, POLLIN, 0 };
    int rc = ::poll(&pf, 1, timeout_ms);
    if (rc <= 0) return 0;
    return ::read(fd_, buf, max);
}

bool SerialTransport::try_parse_frame(MessageCallback& cb) {
    // Need at least 8 bytes to check magic + length
    while (rx_buf_.size() >= FRAME_OVERHEAD) {
        // Find magic
        uint32_t magic = 0;
        std::memcpy(&magic, rx_buf_.data(), 4);
        if (magic != SERIAL_MAGIC) {
            rx_buf_.erase(rx_buf_.begin()); // slide forward
            continue;
        }

        uint32_t plen = 0;
        std::memcpy(&plen, rx_buf_.data() + 4, 4);

        if (plen > 1024 * 1024) {
            // Corrupt length, discard magic
            rx_buf_.erase(rx_buf_.begin(), rx_buf_.begin() + 4);
            continue;
        }

        size_t total = FRAME_OVERHEAD + plen;
        if (rx_buf_.size() < total) break; // need more data

        // Full frame available
        try {
            Message m = Message::deserialize(rx_buf_.data() + FRAME_OVERHEAD,
                                             plen);
            if (cb) cb(m);
        } catch (...) {}

        rx_buf_.erase(rx_buf_.begin(), rx_buf_.begin() + total);
        return true;
    }
    return false;
}

Error SerialTransport::poll(MessageCallback cb, int timeout_ms) {
    if (!open_) return Error::NOT_CONNECTED;

    uint8_t tmp[4096];
    ssize_t n = read_available(tmp, sizeof(tmp), timeout_ms);
    if (n > 0)
        rx_buf_.insert(rx_buf_.end(), tmp, tmp + n);

    // Parse all complete frames
    while (try_parse_frame(cb)) {}

    return Error::OK;
}

} // namespace commframe
