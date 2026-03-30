//
// Created by AWAY on 26-3-30.
//

#pragma once

#include <stack>

#include "../../third-party/kcp/ikcp.h"
#include "uv.h"
#include <unordered_map>

namespace naruto {
    class KcpSession {
    public:
        KcpSession(uint32_t conv, uv_udp_t* udp_handle, const struct sockaddr_in& addr);
        ~KcpSession();

        // 当 Server 收到属于这个 conv 的原始 UDP 包时调用
        void input(const char* data, ssize_t len);

        // 应用层发数据
        int send(const char* data, int len);

        // 每 10ms-20ms 由 Server 驱动一次
        void update(uint32_t current_ms);

        void on_recieved(std::function<void(char* buf, int len)> cb)
        {
            on_client_recieved_ = cb;
        }

    private:
        ikcpcb* kcp_;           // KCP control block
        uv_udp_t* udp_ptr_;
        struct sockaddr_in addr_;
        uint32_t conv_;
        std::function<void(char*, size_t)> on_client_recieved_;

        // KCP 的回调，最终调用 uv_udp_send
        static int kcp_output(const char* buf, int len, ikcpcb* kcp, void* user);
    };

    class KcpServer {
    public:
        KcpServer(int port)
        {
            uv_loop_t* loop = uv_default_loop();

            uv_udp_init(loop, &udp_handle_);
            struct sockaddr_in addr;
            uv_ip4_addr("0.0.0.0", port, &addr);
            uv_udp_bind(&udp_handle_, (const struct sockaddr*)&addr, UV_UDP_REUSEADDR);
        }

        ~KcpServer()
        {
            while (!free_buffers_.empty())
            {
                delete[] free_buffers_.top();
                free_buffers_.pop();
            }
        }

        void start();

        uv_loop_t* loop() const
        {
            return loop_;
        }

    private:
        uv_udp_t udp_handle_;
        uv_timer_t timer_handle_;
        uv_loop_t* loop_;
        int port_;

        std::unordered_map<uint32_t, std::shared_ptr<KcpSession>> sessions_;
        std::stack<char*> free_buffers_;
        static const size_t buffer_size = 65536;

        std::function<void(std::shared_ptr<KcpSession>)> on_connected_;
        std::function<void(std::shared_ptr<KcpSession>)> on_disconnected_;

        // libuv 的 UDP 接收回调
        static void on_msg_recv(uv_udp_t* handle,
                               ssize_t nread,
                               const uv_buf_t* buf,
                               const struct sockaddr* addr,
                               unsigned flags);

        // libuv 的定时器回调，遍历 sessions_ 执行 update
        static void on_timer_update(uv_timer_t* handle);

        // 内存池申请内存
        char* acquire_buffer();

        // 归还内存
        void release_buffer(char* buffer);

        static void on_alloc(uv_handle_t* handle,
                            size_t suggested_size,
                            uv_buf_t* buf);


        // 建立连接
        void connect(int conv, uv_udp_t* handle, const struct sockaddr* addr);
    };
}

