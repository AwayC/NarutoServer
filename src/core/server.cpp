//
// Created by AWAY on 26-3-30.
//

#include "server.h"

namespace naruto
{
    void Server::run()
    {
        kcp_svr_.start();
    }
}