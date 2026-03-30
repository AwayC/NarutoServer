//
// Created by AWAY on 26-3-30.
//

#pragma once
#include "kcp_server.h"

namespace naruto
{
    class Server {
    public:
        Server(int port) : port_(port), kcp_svr_(port)
        {

        }

        void run();

        int port() const
        {
            return port_;
        }

    private:
        KcpServer kcp_svr_;
        int port_;


    };
}

