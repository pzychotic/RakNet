/*
 *  Copyright (c) 2014, Oculus VR, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "PeerScope.h"
#include "RakNetStringMakers.h"
#include "TestHelpers.h"
#include "WinsockScope.h"

#include "RakPeerInterface.h"
#include "RakNetTypes.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

/*
Connects one client to one server over loopback, then asks the client to describe
that single connection through every accessor RakPeerInterface offers. All of them
are looking at the same connection, so all of them must agree.

RakPeerInterface functions explicitly tested:

    NumberOfConnections
    GetSystemList
    IsActive
    GetSystemAddressFromIndex
    GetSystemAddressFromGuid
    GetGuidFromSystemAddress
    GetGUIDFromIndex
    GetExternalID

Exercised indirectly by getting to that point: Startup,
SetMaximumIncomingConnections, Receive, DeallocatePacket, Send, IsConnected.

Also pins SystemAddress's comparison operators, which need no connection.
*/

using namespace RakNet;

namespace {

constexpr unsigned short kServerPort = 30000;
constexpr unsigned short kClientPort = 30001;

// Both bytes of each port are the same, so they compare alike on either byte order.
constexpr unsigned short kLowPort = 0x0101;
constexpr unsigned short kHighPort = 0x0202;

struct ListedAddress
{
    unsigned short port;
    std::string host;
    SystemAddress address;
};

// Every host below on each port, lowest address first: by port, then IPv6 before IPv4, then
// by the address.
std::vector<ListedAddress> ListedAddresses()
{
    std::vector<ListedAddress> list;
    for( unsigned short port : { kLowPort, kHighPort } )
    {
        for( const char* host : {
#if RAKNET_SUPPORT_IPV6 == 1
                 "::", "::1", "::ffff:10.0.0.1", "2001:db8::1", "2001:db8::2", "fe80::1",
#endif
                 "0.0.0.0", "10.0.0.1", "10.0.0.2" } )
        {
            list.push_back( { port, host, SystemAddress( host, port ) } );
        }
    }
    return list;
}

#if RAKNET_SUPPORT_IPV6 == 1
// Not AF_INET or AF_INET6 on Windows or Linux.
constexpr unsigned char kUnrecognisedFamily = 99;

// 10.0.0.1 on kLowPort, with ipv6's address in the bytes an IPv4 address doesn't use.
SystemAddress Ipv4WithLeftovers( const SystemAddress& ipv6 )
{
    SystemAddress ipv4( "10.0.0.1", kLowPort );
    ipv4.address.addr6.sin6_addr = ipv6.address.addr6.sin6_addr;
    return ipv4;
}
#endif

} // namespace

TEST_CASE( "A connected client describes its server identically through every address and guid accessor", "[network]" )
{
    PeerScope peers;

    // Create() rather than Client(), because IsActive() before Startup is itself
    // one of the assertions: false on a fresh instance, true once started.
    RakPeerInterface* client = peers.Create();
    REQUIRE_FALSE( client->IsActive() );

    SocketDescriptor clientSocket( kClientPort, 0 );
    REQUIRE( client->Startup( 1, &clientSocket, 1 ) == RAKNET_STARTED );
    REQUIRE( client->IsActive() );

    RakPeerInterface* server = peers.Server( kServerPort );

    REQUIRE( TestHelpers::WaitAndConnectTwoPeersLocally( client, server, 5000 ) );

    std::vector<SystemAddress> systemList;
    std::vector<RakNetGUID> guidList;
    client->GetSystemList( systemList, guidList );

    // REQUIRE, not CHECK: both lists are indexed below, so a wrong size here is
    // undefined behaviour rather than a second failure message.
    REQUIRE( systemList.size() == guidList.size() );
    REQUIRE( systemList.size() == 1 );

    // CHECK: nothing below reads it.
    CHECK( client->NumberOfConnections() == 1 );

    const SystemAddress serverAddress( "127.0.0.1", kServerPort );
    const SystemAddress clientAddress( "127.0.0.1", kClientPort );
    const RakNetGUID serverGuid = server->GetGuidFromSystemAddress( UNASSIGNED_SYSTEM_ADDRESS );

    // Independent views of the same connection: CHECK, so one broken accessor
    // reports its siblings in the same run instead of hiding them.
    CHECK( systemList[0] == serverAddress );
    CHECK( guidList[0] == serverGuid );
    CHECK( client->GetSystemAddressFromIndex( 0 ) == serverAddress );
    CHECK( client->GetSystemAddressFromGuid( serverGuid ) == serverAddress );
    CHECK( client->GetGuidFromSystemAddress( serverAddress ) == serverGuid );
    CHECK( client->GetGUIDFromIndex( 0 ) == serverGuid );

    // Weak over loopback, where the external address is the internal one. A real
    // check of GetExternalID needs a test that leaves the machine.
    CHECK( client->GetExternalID( serverAddress ) == clientAddress );
}

TEST_CASE( "SystemAddress equality tells apart the port, the family and the address", "[address]" )
{
    WinsockScope winsock;
    const std::vector<ListedAddress> list = ListedAddresses();

    for( const ListedAddress& left : list )
    {
        for( const ListedAddress& right : list )
        {
            CAPTURE( left.address, right.address );
            const bool sameHost = left.host == right.host;
            const bool same = sameHost && left.port == right.port;
            CHECK( ( left.address == right.address ) == same );
            CHECK( ( left.address != right.address ) == !same );
            CHECK( left.address.EqualsExcludingPort( right.address ) == sameHost );
        }
    }
}

TEST_CASE( "SystemAddress orders by port, then IPv6 before IPv4, then by the address", "[address]" )
{
    WinsockScope winsock;
    const std::vector<ListedAddress> list = ListedAddresses();

    for( size_t left = 0; left < list.size(); ++left )
    {
        for( size_t right = 0; right < list.size(); ++right )
        {
            CAPTURE( list[left].address, list[right].address );
            CHECK( ( list[left].address < list[right].address ) == ( left < right ) );
            CHECK( ( list[left].address > list[right].address ) == ( left > right ) );
        }
    }
}

#if RAKNET_SUPPORT_IPV6 == 1
TEST_CASE( "SystemAddress comparisons read only the port and the address of each family", "[address]" )
{
    WinsockScope winsock;

    SystemAddress ipv6( "fe80::1", kLowPort );
    ipv6.address.addr6.sin6_flowinfo = 0;
    ipv6.address.addr6.sin6_scope_id = 2;
    SystemAddress otherScope = ipv6;
    otherScope.address.addr6.sin6_scope_id = 3;
    CHECK( ipv6 == otherScope );
    CHECK_FALSE( ipv6 < otherScope );
    CHECK_FALSE( ipv6 > otherScope );

    // An IPv4 address with the IPv6 one in its unused bytes, and an IPv6 address with the
    // IPv4 one in its flowinfo.
    const SystemAddress ipv4 = Ipv4WithLeftovers( ipv6 );
    SystemAddress otherFlow = ipv6;
    otherFlow.address.addr6.sin6_flowinfo = ipv4.address.addr4.sin_addr.s_addr;
    CHECK( ipv6 == otherFlow );
    CHECK_FALSE( ipv6 < otherFlow );
    CHECK_FALSE( ipv6 > otherFlow );
    const SystemAddress otherLeftovers = Ipv4WithLeftovers( SystemAddress( "2001:db8::1", kLowPort ) );
    CHECK( ipv4 == otherLeftovers );
    CHECK_FALSE( ipv4 < otherLeftovers );
    CHECK_FALSE( ipv4 > otherLeftovers );

    CHECK_FALSE( ipv4 == otherFlow );
    CHECK_FALSE( otherFlow == ipv4 );
    CHECK( otherFlow < ipv4 );
    CHECK_FALSE( ipv4 < otherFlow );
    CHECK( ipv4 > otherFlow );
    CHECK_FALSE( otherFlow > ipv4 );
}

TEST_CASE( "A SystemAddress with an unrecognised family number equals itself", "[address]" )
{
    WinsockScope winsock;

    // Another platform's AF_INET6 arrives like this.
    SystemAddress address( "2001:db8::1", kLowPort );
    address.address.addr4.sin_family = kUnrecognisedFamily;
    CHECK( address == address );
    CHECK( address == SystemAddress( "2001:db8::1", kLowPort ) );
    CHECK_FALSE( address == SystemAddress( "2001:db8::2", kLowPort ) );
}
#endif
