#pragma once

#include "transport.hpp"
#include <string>
#include <atomic>
#include <termios.h>

namespace commframe {

// ─────────────────────────────────────────────
//  SerialConfig
// ─────────────────────────────────────────────
enum class BaudRate : uint32_t {
    BD9600   = 9600,
    BD19200  = 19200,
    BD38400  = 38400,
    BD57600  = 57600,
    BD115200 = 115200,
    BD230400 = 230400,
    BD460800 = 460800,
    BD921600 = 921600,
};

enum class Parity   { NONE, ODD, EVEN };
enum class StopBits { ONE, TWO };
enum class DataBits { D5 = 5, D6 = 6, D7 = 7, D8 = 8 };

struct SerialConfig {
    std::string device    { "/dev/ttyUSB0" };
    BaudRate    baud      { BaudRate::BD115200 };
    DataBits    data_bits { DataBits::D8 };
    StopBits    stop_bits { StopBits::ONE };
    Parity      parity    { Parity::NONE };
    bool        rtscts    { false };      ///< hardware flow control
    bool        xonxoff   { false };      ///< software flow control
    int         vmin      { 1    };       ///< min bytes for read()
    int         vtime     { 5    };       ///< read timeout × 100 ms
};

// ─────────────────────────────────────────────
//  SerialTransport
//
//  Wraps a POSIX TTY fd with termios config.
//  Framing: [4-byte magic][4-byte length][payload]
//  Handles partial reads across multiple poll() calls.
// ─────────────────────────────────────────────
class SerialTransport : public ITransport {
public:
    explicit SerialTransport(SerialConfig cfg);
    ~SerialTransport() override;

    Error open()  override;
    Error close() override;
    Error send(const Message& msg) override;
    Error poll(MessageCallback cb, int timeout_ms = 0) override;
    bool  is_open()  const override;
    const char* name()  const override { return "serial"; }
    TransportKind kind() const override { return TransportKind::SERIAL; }

private:
    SerialConfig      cfg_;
    int               fd_   { -1    };
    std::atomic<bool> open_ { false };
    Bytes             rx_buf_;           ///< partial-read accumulation buffer

    Error  apply_termios();
    Error  write_all(const uint8_t* buf, size_t len);
    ssize_t read_available(uint8_t* buf, size_t max, int timeout_ms);
    bool   try_parse_frame(MessageCallback& cb);
};

} // namespace commframe