#include "ConnectionWaits.h"
#include "MallocProbe.h"
#include "PeerScope.h"
#include "RawSystem.h"
#include "ReliabilityLayerHarness.h"

#include "BitStream.h"
#include "MessageIdentifiers.h"
#include "PacketPriority.h"
#include "RakMemoryOverride.h"
#include "RakNetDefines.h"
#include "RakNetStatistics.h"
#include "RakNetTypes.h"
#include "RakPeerInterface.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <map>
#include <memory>
#include <vector>

/*
What ReliabilityLayer does with the ranges of an ACK or NAK datagram, which any connected
System can make as wide as it likes. The layer keeps a history of the datagrams it sent last,
DATAGRAM_MESSAGE_ID_ARRAY_LENGTH + 1 at most.

- A NAK of every datagram number does not hold up the Peer's update cycle.
- An ACK range ending at 0xFFFFFF, the top datagram number, acks the datagrams it covers and
  no others. The number is an ordinary one, reached after 2^24 datagrams, and the one after it
  is 0.
- Handling an ACK or NAK costs what the layer sent, not what the ranges claim.
- A range that reaches past either end of the history acts on the overlap only.
- Each ack receipt an ACK covers is delivered once, however many of its ranges cover it, and
  also when the datagram has left the history.
- A receipt, for an ACK or for a loss, that cannot be allocated is dropped, and the layer
  carries on.
*/

using namespace RakNet;
using namespace ReliabilityLayerHarness;

namespace {

constexpr uint32_t kTopDatagramNumber = 0xFFFFFF;

constexpr MessageID kMarker = ID_USER_PACKET_ENUM;

// Watchdog for an update cycle that never returns.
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

bool DeliverNak( LayerUnderTest& layer, uint32_t first, uint32_t last )
{
    BitStream nak;
    WriteNakDatagram( nak, first, last );
    return layer.Deliver( nak );
}

// Sends one message of \a bytes bytes in a datagram of its own. Simulated time moves on by a
// microsecond, so hundreds of these reach no resend, receipt or connection timeout.
void SendInOwnDatagram( LayerUnderTest& layer, PacketReliability reliability, int bytes, uint32_t receipt )
{
    std::vector<char> data( (size_t)bytes, 'A' );
    REQUIRE( layer.Layer().Send( data.data(), BytesToBits( bytes ), HIGH_PRIORITY, reliability, 0, true, kMTUSize, RakNet::GetTimeUS(), receipt ) );
    layer.Tick( 1 );
}

// The total size of the reliable messages not acked yet. Messages whose sizes are different
// powers of two show here one bit each.
uint64_t BytesAwaitingAck( LayerUnderTest& layer )
{
    RakNetStatistics statistics;
    layer.Layer().GetStatistics( &statistics );
    return statistics.bytesInResendBuffer;
}

// The total size of the messages resent so far.
uint64_t BytesResent( LayerUnderTest& layer )
{
    RakNetStatistics statistics;
    layer.Layer().GetStatistics( &statistics );
    return statistics.runningTotal[USER_MESSAGE_BYTES_RESENT];
}

// A receipt as the user receives it: the message id, then the receipt number.
constexpr int kReceiptBytes = 5;

// Simulated time, well past the retransmission timeout at which an unacked receipt is a loss.
constexpr CCTimeType kReceiptLossUs = 20000000;

using ReceiptCounts = std::map<uint32_t, int>;

// How often ID_SND_RECEIPT_ACKED arrived for each receipt since the last call.
ReceiptCounts TakeAckedReceipts( LayerUnderTest& layer )
{
    ReceiptCounts acked;
    unsigned char* data = nullptr;
    while( const BitSize_t bits = layer.Layer().Receive( &data ) )
    {
        REQUIRE( bits == BytesToBits( kReceiptBytes ) );
        CHECK( data[0] == ID_SND_RECEIPT_ACKED );
        uint32_t receipt = 0;
        memcpy( &receipt, data + 1, sizeof( receipt ) );
        rakFree_Ex( data, _FILE_AND_LINE_ );
        acked[receipt]++;
    }
    return acked;
}

// Ranges of nearly every datagram number, all in one datagram. An MTU has room for ten times
// as many.
constexpr int kWideRanges = 20;

// Visiting every number the wide ranges claim is 3 * 10^8 steps, far over this in any build.
constexpr TimeUS kHandlingBudgetUs = 100000;

// A run the OS interrupts can miss the budget, so the best of this many counts.
constexpr int kHandlingAttempts = 3;

// The time a layer with a few datagrams in flight takes to handle the datagram that \a write
// writes. Measured on a new layer each time, until one attempt is within kHandlingBudgetUs.
template<class DatagramWriter>
TimeUS TimeToHandleWideRanges( DatagramWriter write )
{
    BitStream datagram;
    write( datagram, std::vector<DatagramNumberRange>( kWideRanges, DatagramNumberRange{ 0, kTopDatagramNumber - 1 } ) );
    REQUIRE( datagram.GetNumberOfBytesUsed() <= (BitSize_t)kMTUSize );

    TimeUS best = 0;
    for( int attempt = 0; attempt < kHandlingAttempts; attempt++ )
    {
        LayerUnderTest layer;
        for( uint32_t receipt = 1; receipt <= 3; receipt++ )
        {
            SendInOwnDatagram( layer, RELIABLE, 1, 0 );
            SendInOwnDatagram( layer, UNRELIABLE_WITH_ACK_RECEIPT, 1, receipt );
        }

        const TimeUS start = RakNet::GetTimeUS();
        CHECK( layer.Deliver( datagram ) );
        const TimeUS elapsed = RakNet::GetTimeUS() - start;
        if( attempt == 0 || elapsed < best )
            best = elapsed;
        if( best < kHandlingBudgetUs )
            break;
    }
    return best;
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

TEST_CASE( "An ACK of wide ranges costs what was sent, not what they claim", "[network]" )
{
    CHECK( TimeToHandleWideRanges( []( BitStream& out, const std::vector<DatagramNumberRange>& ranges ) { WriteAckDatagram( out, ranges ); } ) < kHandlingBudgetUs );
}

TEST_CASE( "A NAK of wide ranges costs what was sent, not what they claim", "[network]" )
{
    CHECK( TimeToHandleWideRanges( []( BitStream& out, const std::vector<DatagramNumberRange>& ranges ) { WriteNakDatagram( out, ranges ); } ) < kHandlingBudgetUs );
}

TEST_CASE( "Overlapping ranges in one ACK deliver each receipt they cover once", "[network]" )
{
    LayerUnderTest layer;
    for( uint32_t receipt = 100; receipt <= 105; receipt++ )
    {
        SendInOwnDatagram( layer, UNRELIABLE_WITH_ACK_RECEIPT, 1, receipt );
    }

    // Datagram numbers 1 to 4, and numbers never sent.
    BitStream ack;
    WriteAckDatagram( ack, { { 1, 3 }, { 2, 2 }, { 2, 4 }, { 1, 4 }, { 6, kTopDatagramNumber } } );
    CHECK( layer.Deliver( ack ) );
    CHECK( TakeAckedReceipts( layer ) == ReceiptCounts{ { 101, 1 }, { 102, 1 }, { 103, 1 }, { 104, 1 } } );

    CHECK( DeliverAck( layer, 0, kTopDatagramNumber ) );
    CHECK( TakeAckedReceipts( layer ) == ReceiptCounts{ { 100, 1 }, { 105, 1 } } );
}

TEST_CASE( "A receipt that cannot be allocated is dropped, and the next one arrives", "[network]" )
{
    LayerUnderTest layer;

    SECTION( "for an unreliable message an ACK covers" )
    {
        SendInOwnDatagram( layer, UNRELIABLE_WITH_ACK_RECEIPT, 1, 100 );
        MallocProbe probe( kReceiptBytes );
        CHECK( DeliverAck( layer, 0, 0 ) );
    }

    SECTION( "for a reliable message an ACK covers" )
    {
        SendInOwnDatagram( layer, RELIABLE_WITH_ACK_RECEIPT, 1, 100 );
        MallocProbe probe( kReceiptBytes );
        CHECK( DeliverAck( layer, 0, 0 ) );
    }

    SECTION( "for a message that was lost" )
    {
        SendInOwnDatagram( layer, UNRELIABLE_WITH_ACK_RECEIPT, 1, 100 );
        MallocProbe probe( kReceiptBytes );
        layer.Advance( kReceiptLossUs );
    }

    CHECK( MallocProbe::OutOfMemoryNotices() == 1 );
    CHECK( layer.ReceiveBits() == 0 );

    SendInOwnDatagram( layer, UNRELIABLE_WITH_ACK_RECEIPT, 1, 101 );
    CHECK( DeliverAck( layer, 1, 1 ) );
    CHECK( TakeAckedReceipts( layer ) == ReceiptCounts{ { 101, 1 } } );
}

TEST_CASE( "An ACK range past either end of the datagram history acks the overlap only", "[network]" )
{
    constexpr uint32_t kHistoryLength = DATAGRAM_MESSAGE_ID_ARRAY_LENGTH + 1;
    constexpr uint32_t kOldest = 10;
    constexpr uint32_t kLast = kOldest + kHistoryLength - 1;

    LayerUnderTest layer;
    for( uint32_t number = 0; number <= kLast; number++ )
    {
        if( number == kOldest - 1 )
            SendInOwnDatagram( layer, RELIABLE, 1, 0 );
        else if( number == kOldest )
            SendInOwnDatagram( layer, RELIABLE, 2, 0 );
        else if( number == kOldest + 1 )
            SendInOwnDatagram( layer, RELIABLE, 4, 0 );
        else if( number == kLast - 1 )
            SendInOwnDatagram( layer, RELIABLE, 8, 0 );
        else if( number == kLast )
            SendInOwnDatagram( layer, RELIABLE, 16, 0 );
        else
            // Receipt numbers start at 1000, so receipt 1000 is datagram 0.
            SendInOwnDatagram( layer, UNRELIABLE_WITH_ACK_RECEIPT, 1, 1000 + number );
    }
    REQUIRE( BytesAwaitingAck( layer ) == 31 );

    // Wholly outside, at either end.
    CHECK( DeliverAck( layer, kOldest - 1, kOldest - 1 ) );
    CHECK( DeliverAck( layer, kLast + 1, kTopDatagramNumber ) );
    CHECK( BytesAwaitingAck( layer ) == 31 );
    CHECK( TakeAckedReceipts( layer ).empty() );

    // Across the start. The two receipts' datagrams have left the history.
    CHECK( DeliverAck( layer, kOldest - 3, kOldest ) );
    CHECK( BytesAwaitingAck( layer ) == 29 );
    CHECK( TakeAckedReceipts( layer ) == ReceiptCounts{ { 1000 + kOldest - 3, 1 }, { 1000 + kOldest - 2, 1 } } );

    // Across the end.
    CHECK( DeliverAck( layer, kLast, kTopDatagramNumber ) );
    CHECK( BytesAwaitingAck( layer ) == 13 );
    CHECK( TakeAckedReceipts( layer ).empty() );

    // Across both.
    CHECK( DeliverAck( layer, 0, kTopDatagramNumber ) );
    CHECK( BytesAwaitingAck( layer ) == 1 );
    const ReceiptCounts rest = TakeAckedReceipts( layer );
    CHECK( rest.size() == kLast + 1 - 5 - 2 );
    for( const auto& [receipt, count] : rest )
    {
        INFO( "receipt " << receipt );
        CHECK( count == 1 );
    }
}

TEST_CASE( "A NAK range past either end of the datagram history resends the overlap only", "[network]" )
{
    constexpr uint32_t kHistoryLength = DATAGRAM_MESSAGE_ID_ARRAY_LENGTH + 1;
    constexpr uint32_t kOldest = 10;
    constexpr uint32_t kLast = kOldest + kHistoryLength - 1;

    LayerUnderTest layer;
    for( uint32_t number = 0; number <= kLast; number++ )
    {
        if( number == kOldest )
            SendInOwnDatagram( layer, RELIABLE, 1, 0 );
        else if( number == kOldest + 1 )
            SendInOwnDatagram( layer, RELIABLE, 2, 0 );
        else if( number == kLast )
            SendInOwnDatagram( layer, RELIABLE, 4, 0 );
        else
            SendInOwnDatagram( layer, UNRELIABLE, 1, 0 );
    }

    // Wholly outside, at either end.
    CHECK( DeliverNak( layer, 0, kOldest - 1 ) );
    CHECK( DeliverNak( layer, kLast + 1, kTopDatagramNumber ) );
    layer.Tick( 1 );
    CHECK( BytesResent( layer ) == 0 );

    // Across the start.
    CHECK( DeliverNak( layer, 0, kOldest ) );
    layer.Tick( 1 );
    CHECK( BytesResent( layer ) == 1 );

    // Across the end. Resends go out oldest message first, so the ones before are acked. The
    // resend above went out in datagram kLast + 1.
    CHECK( DeliverAck( layer, 0, kLast - 1 ) );
    CHECK( DeliverAck( layer, kLast + 1, kLast + 1 ) );
    CHECK( DeliverNak( layer, kLast, kTopDatagramNumber ) );
    layer.Tick( 1 );
    CHECK( BytesResent( layer ) == 1 + 4 );
}
