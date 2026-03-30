//
// Created by AWAY on 26-3-30.
//

#include "kcp_server.h"

#include <iostream>

namespace naruto {
    struct SendCtx
    {
        uv_udp_send_t req;
        std::vector<char> buf;
    };

    static uint32_t iclock() {
        auto now = std::chrono::system_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
        return static_cast<uint32_t>(duration.count());
    }

    /*********  KcpSession **********/
    KcpSession::KcpSession(uint32_t conv, uv_udp_t* udp_handle, const struct sockaddr_in& addr)
        :udp_ptr_(udp_handle), addr_(addr), conv_(conv)
    {
        // 设置回调
        kcp_ = ikcp_create(conv_, (void*)this);
        ikcp_setoutput(kcp_, kcp_output);

        // 极速模式，10ms间隔，2次快速重传
        ikcp_nodelay(kcp_, 1, 10, 2, 1);
        ikcp_wndsize(kcp_, 128, 128);

        std::cout << "[KcpSession] Created, conv = " << conv_ << std::endl;
    }

    KcpSession::~KcpSession()
    {
        if (kcp_)
        {
            ikcp_release(kcp_);
            kcp_ = nullptr;
        }
        std::cout << "[KcpSession] Destroyed, conv = " << conv_ << std::endl;
    }

    /*
     *  data 为去头的原始kcp
     */
    void KcpSession::input(const char* data, ssize_t len)
    {
        ikcp_input(kcp_, data, len);

        char buffer[4096];
        while (true)
        {
            int recv_len = ikcp_recv(kcp_, buffer, 4096);
            if (recv_len < 0) break;
            if (on_client_recieved_) this->on_client_recieved_(buffer, recv_len);
        }
    }

    int KcpSession::send(const char* data, int len)
    {
        return ikcp_send(kcp_, data, len);
    }

    void KcpSession::update(uint32_t current_ms)
    {
        ikcp_update(kcp_, current_ms);
    }

    /*
     *  兼容kcp2k，手动加上包头
     */
    int KcpSession::kcp_output(const char* buf, int len, ikcpcb* kcp, void* user)
    {
        auto* self = static_cast<KcpSession*>(user);

        // 加上包头
        auto* ctx = new SendCtx();
        ctx->buf.resize(len + 1);
        ctx->buf[0] = 0x02;
        memcpy(ctx->buf.data() + 1, buf, len);

        uv_buf_t uv_buf = uv_buf_init(ctx->buf.data(), (unsigned int)ctx->buf.size());

        uv_udp_send_t* send_req = &ctx->req;
        send_req->data = ctx;

        int r = uv_udp_send(send_req, self->udp_ptr_, &uv_buf, 1,
                (const struct sockaddr*)&self->addr_, [](uv_udp_send_t* req, int status)
                {
                    if (status < 0)
                    {
                        std::cerr << "UDP send error" << std::endl;
                    }
                    auto ctx = static_cast<SendCtx*>(req->data);
                    delete ctx;
                });

        if (r < 0)
        {
            std::cerr << "UDP send error" << std::endl;
            delete ctx;
        }

        return r;
    }

    /******** KcpServer *********/
    void KcpServer::start()
    {
        udp_handle_.data = this;
        uv_udp_recv_start(&udp_handle_,
            on_alloc, KcpServer::on_msg_recv);

        uv_timer_init(loop_, &timer_handle_);
        timer_handle_.data = this;
        // 10ms定时器，更新kcp
        uv_timer_start(&timer_handle_, KcpServer::on_timer_update, 10, 10);

        std::cout << "[KcpServer] Listening on port" << port_ << "..." << std::endl;
        uv_run(loop_, UV_RUN_DEFAULT);
    }

    void KcpServer::on_msg_recv(uv_udp_t* handle,
                               ssize_t nread,
                               const uv_buf_t* buf,
                               const struct sockaddr* addr,
                               unsigned flags)
    {
        KcpServer* self = static_cast<KcpServer*>(handle->loop->data);
        self = (KcpServer*)handle->data;

        if (nread <= 0)
        {
            self->release_buffer(buf->base);
            return ;
        }

        // 去头
        uint8_t header = (uint8_t)buf->base[0];
        const char* payload = buf->base + 1;
        size_t payload_len = nread - 1;

        switch (header)
        {
        case 0x01:
            {
                uint32_t conv = 0;
                if (payload_len >= 4)
                {
                    memcpy(&conv, payload, 4);
                    // 建立连接
                    self->connect(conv, handle, addr);
                }
            }
            break;
        case 0x02:
            {
                uint32_t conv = ikcp_getconv(payload);
                auto it = self->sessions_.find(conv);
                if (it != self->sessions_.end())
                {
                    it->second->input(payload, payload_len);
                }
            }
            break;

        default:
            break;
        }

        self->release_buffer(buf->base);
    }

    char* KcpServer::acquire_buffer()
    {
        if (free_buffers_.empty())
        {
            return new char[buffer_size];
        }

        char* buffer = free_buffers_.top();
        free_buffers_.pop();

        return buffer;
    }

    void KcpServer::release_buffer(char* buffer)
    {
        if (buffer == nullptr) return ;
        free_buffers_.push(buffer);
    }

    void KcpServer::on_alloc(uv_handle_t* handle,
                            size_t suggested_size,
                            uv_buf_t* buf)
    {
        auto self = static_cast<KcpServer*>(handle->loop->data);
        buf->base = self->acquire_buffer();
        buf->len = buffer_size;
    }

    void KcpServer::on_timer_update(uv_timer_t* handle)
    {
        auto self = static_cast<KcpServer*>(handle->data);
        uint32_t now = iclock();

        for (auto it = self->sessions_.begin(); it != self->sessions_.end(); ++it) {
            it->second->update(now);
        }
    }

    void KcpServer::connect(int conv, uv_udp_t* handle, const struct sockaddr* addr)
    {
        if (sessions_.find(conv) == sessions_.end())
        {
            auto session = std::make_shared<KcpSession>(conv, handle, *(const struct sockaddr_in*)addr);
            sessions_[conv] = session;

            char buf[5];
            uv_buf_t res_buf = uv_buf_init(buf, 5);
            uv_udp_send_t* send_req = new uv_udp_send_t;
            uv_udp_send(send_req, handle, &res_buf, 1, addr,
                [](uv_udp_send_t* req, int status)
                {
                    delete req;
                });

            on_connected_(session);
        }
    }


}
