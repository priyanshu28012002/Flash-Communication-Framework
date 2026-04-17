#pragma once

#include "transport.hpp"
#include "types.hpp"
#include <string>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>

namespace commframe
{

    // ─────────────────────────────────────────────
    //  TcpConfig
    // ─────────────────────────────────────────────
    struct TcpConfig
    {
        std::string host{"127.0.0.1"};
        uint16_t port{9000};
        bool is_server{false}; ///< true = bind+listen, false = connect
        int backlog{8};        ///< server accept queue
        bool nodelay{true};    ///< TCP_NODELAY
        bool keepalive{true};
        ConnectOptions opts;
    };

    // ─────────────────────────────────────────────
    //  TcpTransport
    //
    //  Server mode: accepts multiple clients, delivers
    //               received messages to poll() callback.
    //               send() broadcasts to all clients.
    //
    //  Client mode: connects to one server.
    // ─────────────────────────────────────────────
    class TcpTransport : public ITransport
    {
    public:
        explicit TcpTransport(TcpConfig cfg);
        ~TcpTransport() override;

        Error open() override;
        Error close() override;
        Error send(const Message &msg) override;
        Error poll(MessageCallback cb, int timeout_ms = 0) override;
        bool is_open() const override;
        const char *name() const override { return "tcp"; }
        TransportKind kind() const override { return TransportKind::TCP; }
        bool is_creator() override { return true ;}
        bool is_active() override { return true ;}
        std::string channel() override{return "TCP";}
        /// Server-only: send to a specific connected client fd
        Error send_to(int client_fd, const Message &msg);

    private:
        TcpConfig cfg_;
        int server_fd_{-1};
        int client_fd_{-1};         ///< client-mode socket
        std::vector<int> peer_fds_; ///< server-mode accepted sockets
        std::mutex peers_mtx_;
        std::atomic<bool> open_{false};

        Error accept_one_client();
        Error recv_message(int fd, Message &out);
        Error send_raw(int fd, const Bytes &data);
        void configure_socket(int fd);
    };

} // namespace commframe
