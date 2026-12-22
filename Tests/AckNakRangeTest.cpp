#include "ConnectionWaits.h"
#include "PeerScope.h"
#include "RawSystem.h"
#include "ReliabilityLayerHarness.h"

#include "BitStream.h"
#include "MessageIdentifiers.h"
#include "PacketPriority.h"
#include "RakNetStatistics.h"
#include "RakNetTypes.h"
#include "RakPeerInterface.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>

/*
What ReliabilityLayer does with the ranges of an ACK or NAK datagram that end at 0xFFFFFF,
the top datagram number. It is an ordinary number, reached after 2^24 datagrams, and the one
after it is 0.

- A NAK of every datagram number does not hold up the Peer's update cycle.
- An ACK range ending there acks the datagrams it covers and no others.
*/

using namespace RakNet;
using namespace ReliabilityLayerHarness;

namespace {

constexpr uint32_t kTopDatagramNumber = 0xFFFFFF;

constexpr MessageID kMarker = ID_USER_PACKET_ENUM;

// Watchdog for an update cycle that never returns. Visiting every datagram number takes
// seconds in a sanitizer build.
constexpr TimeMS kUpdateCycleBudgetMs = 60000;

// Outlasts the watchdog, so a slow cycle doesn't time the connection out.
constexpr TimeMS kConnectionTimeoutMs = 2 * kUpdateCycleBudgetMs;

int MessagesAwaitingAck( LayerUnderTest& layer )
{
    RakNetStatistics statistics;
    layer.Layer().GetStatistics( &statistics );
    return (int)statistics.messagesInResendBuffer;
}

// Sends one RELIABLE message in a datagram of its own. The first gets datagram number 0.
void SendReliableDatagram( LayerUnderTest& layer )
{
    char data[] = { 'A' };
    REQUIRE( layer.Layer().Send( data, BytesToBits( sizeof( data ) ), HIGH_PRIORITY, RELIABLE, 0, true, kMTUSize, RakNet::GetTimeUS(), 0 ) );
    layer.Advance( kTickMicroseconds );
}

bool DeliverAck( LayerUnderTest& layer, uint32_t first, uint32_t last )
{
    BitStream ack;
    WriteAckDatagram( ack, first, last );
    return layer.Deliver( ack );
}

} // namespace

TEST_CASE( "A NAK of every datagram number does not hold up the update cycle", "[network]" )
{
    auto peers = std::make_unique<PeerScope>();
    RakPeerInterface* server = peers->Server( 0 );
    server->SetTimeoutTime( kConnectionTimeoutMs, UNASSIGNED_SYSTEM_ADDRESS );

    RawSystemHarness::RawSystem system( ConnectionWaits::LoopbackAddressOf( server ), 0x1234 );
    system.CompleteConnection( server );

    BitStream nak;
    WriteNakDatagram( nak, 0, kTopDatagramNumber );
    system.Send( nak );

    // Handled after the NAK, so its arrival shows the NAK was finished with.
    BitStream marker;
    marker.Write( kMarker );
    system.SendUnreliable( marker );

    const bool gotMarker = ConnectionWaits::WaitForMessage( server, kMarker, kUpdateCycleBudgetMs );
    if( !gotMarker )
    {
        // Shutdown would wait for the stuck network thread, so the Peer is leaked.
        (void)peers.release();
    }
    REQUIRE( gotMarker );
}

TEST_CASE( "An ACK range ending at the top datagram number acks the datagrams it covers", "[network]" )
{
    LayerUnderTest layer;
    for( int sent = 1; sent <= 3; sent++ )
    {
        SendReliableDatagram( layer );
        REQUIRE( MessagesAwaitingAck( layer ) == sent );
    }

    CHECK( DeliverAck( layer, kTopDatagramNumber, kTopDatagramNumber ) );
    CHECK( MessagesAwaitingAck( layer ) == 3 );

    CHECK( DeliverAck( layer, 1, kTopDatagramNumber ) );
    CHECK( MessagesAwaitingAck( layer ) == 1 );

    CHECK( DeliverAck( layer, 0, 0 ) );
    CHECK( MessagesAwaitingAck( layer ) == 0 );
}
