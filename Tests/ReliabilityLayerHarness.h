#pragma once

#include "BitStream.h"
#include "GetTime.h"
#include "RakMemoryOverride.h"
#include "RakNetSocket2.h"
#include "ReliabilityLayer.h"
#include "WinsockScope.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <vector>

/*
Drives a ReliabilityLayer with hand-built datagrams, the way a hostile System would
rather than the way RakNet's own sender does. Shared by the tests that need to send the
layer something a Peer never would.

Datagrams are built by hand because there is no supported way to ask a Peer to send a
malformed one. ReliabilityLayer is driven directly: HandleSocketReceiveFromConnectedPlayer,
Update and Receive are all public, and Update takes the current time as a parameter, so a
timer can be walked past in simulated time without the test sleeping.
*/

namespace ReliabilityLayerHarness {

using namespace RakNet;

constexpr int kMTUSize = 1492;
constexpr unsigned short kUnusedPeerPort = 30001;

// Any splitPacketId, arbitrary: nothing in the layer treats a particular value
// specially, it only has to be consistent within one message.
constexpr SplitPacketIdType kSplitPacketId = 7;

// Short enough that a reaper's simulated-time walk stays under a hundred Update calls;
// Update clamps each tick to 100 ms.
constexpr RakNet::TimeMS kTimeoutTime = 1000;

// Update clamps timeSinceLastTick to 100 ms, so anything larger is wasted motion.
constexpr CCTimeType kTickMicroseconds = 100000;

// ---------------------------------------------------------------------------
// Datagram construction
//
// Mirrors DatagramHeaderFormat::Serialize and
// ReliabilityLayer::WriteToBitStreamFromInternalPacket, which are both private to
// ReliabilityLayer.cpp. Kept field-for-field in the same order as those two so a
// wire-format change shows up here as a diff rather than as a mystery.
// ---------------------------------------------------------------------------

/// One message as it goes on the wire. By default a chunk of a two-chunk split message
/// carrying one byte, the wire minimum.
struct WireMessage
{
    PacketReliability reliability = UNRELIABLE;
    MessageNumberType reliableMessageNumber = 0;
    OrderingIndexType orderingIndex = 0;
    OrderingIndexType sequencingIndex = 0;
    unsigned char orderingChannel = 0;
    bool isSplit = true;
    SplitPacketIndexType splitPacketCount = 2;
    SplitPacketIdType splitPacketId = kSplitPacketId;
    SplitPacketIndexType splitPacketIndex = 0;
    /// Repeated payloadBytes times, unless payloadData is set.
    unsigned char payload = 'A';
    unsigned short payloadBytes = 1;
    /// payloadBytes bytes to send instead of repeating payload. Not owned.
    const unsigned char* payloadData = nullptr;
    /// Claimed length in bits, for a message that ends mid-byte. 0 claims payloadBytes whole
    /// bytes. payloadBytes bytes are sent either way, so it must be payloadBits rounded up.
    unsigned short payloadBits = 0;
};

inline void WriteDatagramHeader( BitStream& out, DatagramSequenceNumberType datagramNumber )
{
    out.Write( true );  // isValid
    out.Write( false ); // isACK
    out.Write( false ); // isNAK
    out.Write( false ); // isPacketPair
    out.Write( false ); // isContinuousSend
    out.Write( false ); // needsBAndAs
    out.AlignWriteToByteBoundary();
    out.Write( datagramNumber );
}

/// Datagram numbers first through last, as an ACK or NAK claims them.
struct DatagramNumberRange
{
    DatagramSequenceNumberType first;
    DatagramSequenceNumberType last;
};

/// An ACK or NAK datagram's ranges, as SequenceRanges::Serialize writes them.
inline void WriteDatagramNumberRanges( BitStream& out, const std::vector<DatagramNumberRange>& ranges )
{
    out.AlignWriteToByteBoundary();
    out.Write( (unsigned short)ranges.size() );
    for( const DatagramNumberRange& range : ranges )
    {
        const bool single = range.first == range.last;
        out.Write( (unsigned char)( single ? 1 : 0 ) );
        out.Write( range.first );
        if( !single )
            out.Write( range.last );
    }
}

/// An ACK datagram for \a ranges, without the B and AS.
inline void WriteAckDatagram( BitStream& out, const std::vector<DatagramNumberRange>& ranges )
{
    out.Write( true );  // isValid
    out.Write( true );  // isACK
    out.Write( false ); // hasBAndAS
    WriteDatagramNumberRanges( out, ranges );
}

/// An ACK datagram for \a first through \a last, without the B and AS.
inline void WriteAckDatagram( BitStream& out, DatagramSequenceNumberType first, DatagramSequenceNumberType last )
{
    WriteAckDatagram( out, { { first, last } } );
}

/// A NAK datagram for \a ranges.
inline void WriteNakDatagram( BitStream& out, const std::vector<DatagramNumberRange>& ranges )
{
    out.Write( true );  // isValid
    out.Write( false ); // isACK
    out.Write( true );  // isNAK
    WriteDatagramNumberRanges( out, ranges );
}

/// A NAK datagram for \a first through \a last.
inline void WriteNakDatagram( BitStream& out, DatagramSequenceNumberType first, DatagramSequenceNumberType last )
{
    WriteNakDatagram( out, { { first, last } } );
}

inline void WriteWireMessage( BitStream& out, const WireMessage& message )
{
    out.AlignWriteToByteBoundary();

    unsigned char tempChar = (unsigned char)message.reliability;
    out.WriteBits( &tempChar, 3, true );
    out.Write( message.isSplit ); // hasSplitPacket
    out.AlignWriteToByteBoundary();

    unsigned short dataBitLength = message.payloadBits != 0 ? message.payloadBits : (unsigned short)BytesToBits( message.payloadBytes );
    out.WriteAlignedVar16( (const char*)&dataBitLength );

    if( message.reliability == RELIABLE ||
        message.reliability == RELIABLE_SEQUENCED ||
        message.reliability == RELIABLE_ORDERED )
    {
        out.Write( message.reliableMessageNumber );
    }
    out.AlignWriteToByteBoundary();

    if( message.reliability == UNRELIABLE_SEQUENCED || message.reliability == RELIABLE_SEQUENCED )
    {
        out.Write( message.sequencingIndex );
    }

    if( message.reliability == UNRELIABLE_SEQUENCED ||
        message.reliability == RELIABLE_SEQUENCED ||
        message.reliability == RELIABLE_ORDERED )
    {
        out.Write( message.orderingIndex );
        tempChar = message.orderingChannel;
        out.WriteAlignedVar8( (const char*)&tempChar );
    }

    if( message.isSplit )
    {
        out.WriteAlignedVar32( (const char*)&message.splitPacketCount );
        out.WriteAlignedVar16( (const char*)&message.splitPacketId );
        out.WriteAlignedVar32( (const char*)&message.splitPacketIndex );
    }

    if( message.payloadData != nullptr )
    {
        out.WriteAlignedBytes( message.payloadData, message.payloadBytes );
        return;
    }
    for( unsigned short i = 0; i < message.payloadBytes; i++ )
    {
        out.WriteAlignedBytes( &message.payload, 1 );
    }
}

// ---------------------------------------------------------------------------
// Harness
// ---------------------------------------------------------------------------

/// A UDP socket bound on loopback at an OS-assigned port, with no polling thread: every
/// read from it is explicit, and it starts no RakNet thread, unlike a started Peer's
/// socket.
class BoundSocket
{
public:
    BoundSocket()
    {
        char hostAddress[] = "127.0.0.1";

        RNS2_BerkleyBindParameters bindParameters;
        memset( &bindParameters, 0, sizeof( bindParameters ) );
        bindParameters.port = 0;
        bindParameters.hostAddress = hostAddress;
        bindParameters.addressFamily = AF_INET;
        bindParameters.type = SOCK_DGRAM;
        bindParameters.protocol = 0;
        bindParameters.nonBlockingSocket = false;
        bindParameters.eventHandler = 0;

        REQUIRE( m_socket.Bind( &bindParameters, _FILE_AND_LINE_ ) == BR_SUCCESS );
    }

    BoundSocket( const BoundSocket& ) = delete;
    BoundSocket& operator=( const BoundSocket& ) = delete;

    RNS2_Berkley& Get() { return m_socket; }
    const RNS2_Berkley& Get() const { return m_socket; }

private:
    // No RakPeer holds Winsock for this socket. First, so it outlives the socket.
    WinsockScope m_winsock;
    RNS2_Berkley m_socket;
};

/// A ReliabilityLayer plus the arguments its public entry points demand, so a test
/// body reads as Deliver()/Tick()/Receive() and nothing else.
///
/// The layer sends through a BoundSocket of its own - acks once a message completes,
/// acks and resends on Update - to kUnusedPeerPort, so the traffic goes nowhere. It
/// starts no RakNet thread.
class LayerUnderTest
{
public:
    LayerUnderTest()
    : m_socket( &m_boundSocket.Get() )
    , m_address( "127.0.0.1", kUnusedPeerPort )
    {
        ResetForReuse();

        // Reset stamps lastUpdateTime from the real clock, and Update ignores any time
        // at or before it. Start just past that so simulated time only moves forward.
        m_time = RakNet::GetTimeUS() + kTickMicroseconds;
    }

    /// Hand one datagram to the layer as though it had just arrived from the far side.
    bool Deliver( const BitStream& datagram )
    {
        return m_layer.HandleSocketReceiveFromConnectedPlayer(
            (const char*)datagram.GetData(), (unsigned int)datagram.GetNumberOfBytesUsed(),
            m_address, m_plugins, kMTUSize, m_socket, m_time, m_updateBitStream );
    }

    /// One datagram carrying \a messages, with the next datagram number.
    bool DeliverMessages( const std::vector<WireMessage>& messages )
    {
        BitStream datagram;
        WriteDatagramHeader( datagram, m_datagramNumber++ );
        for( const WireMessage& message : messages )
        {
            WriteWireMessage( datagram, message );
        }
        return Deliver( datagram );
    }

    /// One datagram carrying one message, with the next datagram number.
    bool DeliverChunk( const WireMessage& chunk )
    {
        return DeliverMessages( { chunk } );
    }

    /// Advance simulated time by \a microseconds, calling Update as often as a real
    /// Peer would - Update clamps each tick, so one long jump is not the same thing.
    void Advance( CCTimeType microseconds )
    {
        for( CCTimeType elapsed = 0; elapsed < microseconds; elapsed += kTickMicroseconds )
        {
            Tick( kTickMicroseconds );
        }
    }

    /// One Update, \a microseconds of simulated time after the last.
    void Tick( CCTimeType microseconds )
    {
        m_time += microseconds;
        m_layer.Update( m_socket, m_address, kMTUSize, m_time, 0, m_plugins, m_updateBitStream );
    }

    /// One Update at the real clock's time, for the few timers the layer reads from the
    /// real clock rather than from its time parameter. Simulated time is not wound back.
    void UpdateNow()
    {
        const CCTimeType now = RakNet::GetTimeUS();
        if( now > m_time )
        {
            m_time = now;
        }
        m_layer.Update( m_socket, m_address, kMTUSize, m_time, 0, m_plugins, m_updateBitStream );
    }

    /// Number of bits of user message waiting, freeing whatever it dequeues.
    BitSize_t ReceiveBits()
    {
        unsigned char* data = nullptr;
        BitSize_t bits = m_layer.Receive( &data );
        if( data != nullptr )
        {
            rakFree_Ex( data, _FILE_AND_LINE_ );
        }
        return bits;
    }

    bool IsDeadConnection() { return m_layer.IsDeadConnection(); }

    /// What RakPeer::SetSplitMessageProgressInterval pushes into each layer. Deliberately
    /// not called by the constructor: the default the layer starts with is what several
    /// cases are about.
    void SetProgressInterval( int interval ) { m_layer.SetSplitMessageProgressInterval( interval ); }

    /// Put the layer back the way the constructor found it, the way RakPeer does when a
    /// System's slot in remoteSystemList is handed to the next connection.
    void ResetForReuse()
    {
        m_layer.Reset( true, kMTUSize );
        m_layer.SetTimeoutTime( kTimeoutTime );
        m_datagramNumber = 0;
    }

    /// The layer itself, for what the wrappers above do not cover.
    ReliabilityLayer& Layer() { return m_layer; }

private:
    BoundSocket m_boundSocket;
    ReliabilityLayer m_layer;
    RakNetSocket2* m_socket;
    SystemAddress m_address;
    std::vector<PluginInterface2*> m_plugins;
    BitStream m_updateBitStream;
    CCTimeType m_time = 0;
    DatagramSequenceNumberType m_datagramNumber = 0;
};

} // namespace ReliabilityLayerHarness
