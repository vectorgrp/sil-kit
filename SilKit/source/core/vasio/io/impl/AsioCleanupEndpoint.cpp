// SPDX-FileCopyrightText: 2023 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/io/impl/AsioCleanupEndpoint.hpp"

#include "core/vasio/io/impl/AsioLocalSocketGuard.hpp"


namespace VSilKit {


void CleanupEndpoint(const asio::ip::tcp::endpoint&)
{
    // nothing to do
}


void CleanupEndpoint(const asio::local::stream_protocol::endpoint& ep)
{
    RemoveLocalSocketFile(ep.path());
}


} // namespace VSilKit
