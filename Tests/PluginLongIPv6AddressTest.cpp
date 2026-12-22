#include "Plugins/NatPunchthroughClient.h"
#include "Plugins/Router2.h"

#include "BitStream.h"
#include "ConnectionWaits.h"
#include "GetTime.h"
#include "MessageIdentifiers.h"
#include "PeerScope.h"
#include "RakNetTypes.h"
#include "RakPeerInterface.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

/*
NatPunchthroughClient and Router2 write an address they are to answer or punch to into a
stack buffer, to send to it and to name it in a debug message. An IPv6 address with no zeros
to compress is 39 characters, 45 with its port, and must fit. The debug messages show it
whole; AddressSanitizer reports a buffer too small for it.

Nothing answers at the address, which RFC 3849 reserves for documentation.
*/

using namespace RakNet;

namespace {

#if RAKNET_SUPPORT_IPV6 == 1

// Ports no other test uses.
constexpr unsigned short kFacilitatorPort = 31114;

constexpr const char* kLongAddress = "2001:db8:1234:5678:9abc:def0:1234:5678";

// Hang guard. The client punches a few update cycles after it is told to.
constexpr TimeMS kPunchBudgetMs = 5000;

bool AnyContains( const std::vector<std::string>& messages, const std::string& text )
{
    for( const std::string& message : messages )
    {
        if( message.find( text ) != std::string::npos )
            return true;
    }
    return false;
}

struct PunchthroughMessages : public NatPunchthroughDebugInterface
{
    void OnClientMessage( const char* msg ) override { messages.push_back( msg ); }
    std::vector<std::string> messages;
};

struct Router2Messages : public Router2DebugInterface
{
    void ShowFailure( const char* message ) override { messages.push_back( message ); }
    void ShowDiagnostic( const char* message ) override { messages.push_back( message ); }
    std::vector<std::string> messages;
};

#endif

} // namespace

TEST_CASE( "NatPunchthroughClient punches to the longest IPv6 address a facilitator reports", "[network]" )
{
#if RAKNET_SUPPORT_IPV6 == 1
    // Before the PeerScope, so they outlive the peers.
    PunchthroughMessages debug;
    NatPunchthroughClient punch;
    punch.SetDebugInterface( &debug );

    PeerScope peers;
    RakPeerInterface* facilitator = peers.Server( kFacilitatorPort );
    RakPeerInterface* client = peers.Client();
    client->AttachPlugin( &punch );
    ConnectionWaits::ConnectAndWait( client, facilitator );

    const SystemAddress target( kLongAddress, 65535 );
    BitStream connectAtTime;
    connectAtTime.Write( (MessageID)ID_TIMESTAMP );
    connectAtTime.Write( GetTime() );
    connectAtTime.Write( (MessageID)ID_NAT_CONNECT_AT_TIME );
    connectAtTime.Write( (uint16_t)1 );
    connectAtTime.Write( target );
    for( int i = 0; i < MAXIMUM_NUMBER_OF_INTERNAL_IDS; i++ )
        connectAtTime.Write( target );
    connectAtTime.Write( RakNetGUID( 1001 ) );
    connectAtTime.Write( false );
    REQUIRE( facilitator->Send( &connectAtTime, HIGH_PRIORITY, RELIABLE_ORDERED, 0, client->GetMyGUID(), false ) != 0 );

    const std::string expected = std::string( "system address " ) + kLongAddress + "|65535";
    const TimeMS deadline = GetTimeMS() + kPunchBudgetMs;
    while( !AnyContains( debug.messages, expected ) && !ConnectionWaits::Expired( deadline ) )
    {
        ConnectionWaits::Drain( client );
        ConnectionWaits::Drain( facilitator );
        std::this_thread::sleep_for( std::chrono::milliseconds( ConnectionWaits::kPollInterval ) );
    }

    CHECK( AnyContains( debug.messages, expected ) );

    client->DetachPlugin( &punch );
#else
    SKIP( "RAKNET_SUPPORT_IPV6 is 0, so SystemAddress has no AF_INET6 member." );
#endif
}

TEST_CASE( "Router2 replies to the longest IPv6 address", "[router2]" )
{
#if RAKNET_SUPPORT_IPV6 == 1
    // Before the PeerScope, so they outlive the peer.
    Router2Messages debug;
    Router2 router2;
    router2.SetDebugInterface( &debug );

    PeerScope peers;
    RakPeerInterface* peer = peers.Client();
    peer->AttachPlugin( &router2 );

    unsigned char data[] = { ID_OUT_OF_BAND_INTERNAL, ID_ROUTER_2_REPLY_TO_SENDER_PORT };
    Packet packet{};
    packet.data = data;
    packet.length = sizeof( data );
    packet.systemAddress = SystemAddress( kLongAddress, 65535 );
    packet.guid = RakNetGUID( 1001 );

    CHECK( router2.OnReceive( &packet ) == RR_STOP_PROCESSING_AND_DEALLOCATE );

    CHECK( AnyContains( debug.messages, std::string( "Got ID_ROUTER_2_REPLY_TO_SENDER_PORT 65535 on address " ) + kLongAddress + "," ) );

    peer->DetachPlugin( &router2 );
#else
    SKIP( "RAKNET_SUPPORT_IPV6 is 0, so SystemAddress has no AF_INET6 member." );
#endif
}
