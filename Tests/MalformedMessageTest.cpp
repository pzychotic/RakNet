#include "ReliabilityLayerHarness.h"

#include "MTUSize.h"
#include "RakMemoryOverride.h"

#include <catch2/catch_test_macros.hpp>

/*
A connected System controls every field of a message it sends, so a message whose fields
make no sense is dropped, and neither aborts a build with assertions on nor sizes an
allocation. A message carries its length in bits in a 16-bit field, so it can claim up to
8 KiB, more than any datagram RakNet receives can hold.
*/

using namespace RakNet;

namespace {

using namespace ReliabilityLayerHarness;

/// Well formed: one byte, unreliable, not split. Each case breaks one thing about it.
WireMessage OrdinaryMessage()
{
    WireMessage message;
    message.isSplit = false;
    return message;
}

/// Writes to \a out one datagram holding \a message, without its last \a missingBytes bytes.
void WriteCutDatagram( BitStream& out, DatagramSequenceNumberType datagramNumber, const WireMessage& message, unsigned int missingBytes )
{
    BitStream whole;
    WriteDatagramHeader( whole, datagramNumber );
    WriteWireMessage( whole, message );
    out.WriteAlignedBytes( whole.GetData(), (unsigned int)whole.GetNumberOfBytesUsed() - missingBytes );
}

/// Checks that \a malformed is dropped and that the layer still delivers a message after it.
void CheckDropped( const WireMessage& malformed, unsigned int missingBytes = 0 )
{
    LayerUnderTest layer;

    BitStream datagram;
    WriteCutDatagram( datagram, 0, malformed, missingBytes );
    CHECK( layer.Deliver( datagram ) );
    CHECK( layer.ReceiveBits() == 0 );
    CHECK_FALSE( layer.IsDeadConnection() );

    BitStream next;
    WriteCutDatagram( next, 1, OrdinaryMessage(), 0 );
    CHECK( layer.Deliver( next ) );
    CHECK( layer.ReceiveBits() == 8 );
}

void* ( *previousMalloc )( size_t, const char*, unsigned int ) = nullptr;
size_t largestAllocation = 0;

void* RecordLargest( size_t size, const char* file, unsigned int line )
{
    if( size > largestAllocation )
    {
        largestAllocation = size;
    }
    return previousMalloc( size, file, line );
}

} // namespace

TEST_CASE( "A message of zero length is dropped", "[network][malformed]" )
{
    WireMessage message = OrdinaryMessage();
    // Its message number makes it long enough not to be taken for leftover bits.
    message.reliability = RELIABLE;
    message.payloadBytes = 0;
    CheckDropped( message );
}

TEST_CASE( "A message on an ordering channel that does not exist is dropped", "[network][malformed]" )
{
    WireMessage message = OrdinaryMessage();
    message.reliability = RELIABLE_ORDERED;
    message.orderingChannel = 32;
    CheckDropped( message );
}

TEST_CASE( "A chunk whose split packet index is at its count is dropped", "[network][malformed]" )
{
    WireMessage message;
    message.splitPacketCount = 2;
    message.splitPacketIndex = 2;
    CheckDropped( message );
}

TEST_CASE( "A message claiming more bytes than its datagram holds is dropped", "[network][malformed]" )
{
    WireMessage message = OrdinaryMessage();
    message.payloadBytes = 100;
    CheckDropped( message, 1 );
}

TEST_CASE( "A message claiming 8 KiB is dropped without allocating for it", "[network][malformed]" )
{
    WireMessage message = OrdinaryMessage();
    message.payloadBytes = 8191; // the most whole bytes the 16-bit length in bits can claim

    // All but one byte is missing, so the datagram itself is small.
    LayerUnderTest layer;
    BitStream datagram;
    WriteCutDatagram( datagram, 0, message, 8190 );

    // The hook is global and not thread-safe, but no RakNet thread runs here.
    previousMalloc = GetMalloc_Ex();
    largestAllocation = 0;
    SetMalloc_Ex( &RecordLargest );
    CHECK( layer.Deliver( datagram ) );
    SetMalloc_Ex( previousMalloc );
    CHECK( largestAllocation < MAXIMUM_MTU_SIZE );

    CheckDropped( message, 8190 );
}

TEST_CASE( "A message as long as the largest datagram is dropped", "[network][malformed]" )
{
    WireMessage message = OrdinaryMessage();

    SECTION( "one byte shorter is delivered" )
    {
        LayerUnderTest layer;
        message.payloadBytes = MAXIMUM_MTU_SIZE - 1;
        CHECK( layer.DeliverMessages( { message } ) );
        CHECK( layer.ReceiveBits() == BytesToBits( MAXIMUM_MTU_SIZE - 1 ) );
    }

    SECTION( "that long is dropped" )
    {
        message.payloadBytes = MAXIMUM_MTU_SIZE;
        CheckDropped( message );
    }
}
