/*
 *  Copyright (c) 2014, Oculus VR, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

/// \file
/// \brief \b [Internal] Datagram reliable, ordered, unordered and sequenced sends.  Flow control.  Message splitting, reassembly, and coalescence.
///

#pragma once

#include "RakMemoryOverride.h"
#include "MTUSize.h"
#include "PacketPriority.h"
#include "BitStream.h"
#include "InternalPacket.h"
#include "RakNetStatistics.h"
#include "SequenceRanges.h"
#include "RakNetDefines.h"
#include "NativeFeatureIncludes.h"
#include "PluginInterface2.h"
#include "RakNetSocket2.h"
#include "CCRakNetSlidingWindow.h"

#include <atomic>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <queue>
#include <random>
#include <vector>

namespace RakNet {

/// Number of ordered streams available. You can use up to 32 ordered streams
inline constexpr unsigned char NUMBER_OF_ORDERED_STREAMS = 32; // 2^5

inline constexpr int RESEND_TREE_ORDER = 32;

/// Forward declarations
class PluginInterface2;
typedef uint64_t reliabilityHeapWeightType;


/// Upper bound on the splitPacketCount this Peer will accept off the wire.
///
/// Derived, not chosen: 65536 is 2^16, the keyspace of the 16-bit SplitPacketIdType
/// (InternalPacket.h), which already bounds the number of simultaneously live
/// split-packet channels at 65,536. Both split-packet limits therefore come from the
/// same wire field.
///
/// It costs 512 KiB for the pointer array of one fully-populated channel, and still
/// accepts messages of 65536 x 516 = 33.8 MiB at MTU 576 and 65536 x 1432 = 93.8 MiB
/// at MTU 1492 - beyond anything a conforming sender produces, since a real sender's
/// count is bounded by its own message size and MTU.
///
/// Without a bound, splitPacketCount is read straight off the wire unvalidated and
/// Preallocate below touches every page of the array it allocates, so a single
/// 14-byte message can ask for 16 GiB and a single 1492-byte datagram carrying 105 of
/// them can ask for over a terabyte.
inline constexpr SplitPacketIndexType MAXIMUM_SPLIT_PACKET_COUNT = 65536;

class SortedSplittedPackets
{
private:
    InternalPacket** data;
    unsigned int allocation_size;
    unsigned int addedPacketsCount;
    SplitPacketIdType packetId;

public:
    SortedSplittedPackets()
    {
        data = NULL;
        allocation_size = 0;
        addedPacketsCount = 0;
    }
    ~SortedSplittedPackets()
    {
        if( data != NULL )
        {
            rakFree_Ex( data, _FILE_AND_LINE_ );
        }
    }

    /// Whether Preallocate will size a channel for \a count chunks.
    static bool IsHonouredCount( SplitPacketIndexType count )
    {
        return count != 0 && count <= MAXIMUM_SPLIT_PACKET_COUNT;
    }

    /// Whether \a chunk has a length reassembly can place. Chunks are joined at byte offsets,
    /// so only the last may end mid-byte. SplitPacket cuts on whole bytes, so no conforming
    /// sender produces any other.
    static bool IsHonouredLength( const InternalPacket* chunk )
    {
        return chunk->dataBitLength % 8 == 0 || chunk->splitPacketIndex + 1 == chunk->splitPacketCount;
    }

    /// Reserve room for every chunk of the split message \a internalPacket belongs to.
    /// \retval false The count is 0 or above MAXIMUM_SPLIT_PACKET_COUNT, or the
    /// allocation failed. The object is left unallocated and must not be used.
    bool Preallocate( InternalPacket* internalPacket, const char* file, unsigned int line )
    {
        RakAssert( data == NULL );

        const SplitPacketIndexType count = internalPacket->splitPacketCount;
        if( !IsHonouredCount( count ) )
        {
            return false;
        }

        // rakMalloc_Ex rather than OP_NEW_ARRAY: a remote System drives this size, even
        // capped, so failure here has to be a return value the caller can act on.
        // OP_NEW_ARRAY's allocation failure is fatal (ADR-0004), and a null check is not.
        data = (InternalPacket**)rakMalloc_Ex( sizeof( InternalPacket* ) * (size_t)count, file, line );
        if( data == NULL )
        {
            return false;
        }

        memset( data, 0, sizeof( InternalPacket* ) * (size_t)count );
        allocation_size = count;
        packetId = internalPacket->splitPacketId;
        return true;
    }
    /// Whether Add would store \a internalPacket. Lets a caller refuse a chunk that does not
    /// belong here before charging for it.
    bool Accepts( const InternalPacket* internalPacket ) const
    {
        RakAssert( data != NULL );
        RakAssert( packetId == internalPacket->splitPacketId );

        // Every field tested below arrives off the wire, so none of them may be guarded by
        // a RakAssert: a System must not be able to abort a debug build, and an assert
        // compiled out of a release build is no bound at all.
        //
        // The channel was sized once, from the splitPacketCount of whichever chunk under
        // this splitPacketId arrived first, and nothing upstream of here checks that later
        // chunks agree with it - CreateInternalPacketFromBitStream only tests
        // splitPacketIndex < splitPacketCount, both read out of the same datagram. So a
        // chunk claiming count=2 opens a two-slot channel, and a following chunk claiming
        // count=65536, index=60000 passes that gate and arrives here. Both counts are under
        // MAXIMUM_SPLIT_PACKET_COUNT, so the cap does not close this.
        //
        // The disagreeing count is the real inconsistency, and rejecting it also bounds the
        // index; the index is still checked on its own so this stays correct if the count
        // test is ever relaxed.
        if( internalPacket->splitPacketCount != allocation_size )
        {
            return false;
        }
        if( internalPacket->splitPacketIndex >= allocation_size )
        {
            return false;
        }

        if( !IsHonouredLength( internalPacket ) )
        {
            return false;
        }

        // A duplicate chunk, which is reachable from the wire as well: an UNRELIABLE split
        // message is not deduplicated by message number, so the same index can simply be
        // sent twice.
        return data[internalPacket->splitPacketIndex] == NULL;
    }
    /// Store \a internalPacket in the slot its splitPacketIndex names.
    /// \retval false Accepts is false for the chunk. Nothing was stored, and the caller still
    /// owns the chunk.
    bool Add( InternalPacket* internalPacket, const char* file, unsigned int line )
    {
        if( !Accepts( internalPacket ) )
        {
            return false;
        }

        data[internalPacket->splitPacketIndex] = internalPacket;
        ++addedPacketsCount;
        return true;
    }

    unsigned int AllocSize()
    {
        return allocation_size;
    }
    unsigned int AddedPacketsCount()
    {
        return addedPacketsCount;
    }
    InternalPacket* Get( unsigned int index )
    {
        RakAssert( data != NULL );
        RakAssert( index < allocation_size );
        return data[index];
    }
    /// The slots in index order, null where no chunk has arrived.
    InternalPacket* const* begin() const
    {
        return data;
    }
    InternalPacket* const* end() const
    {
        return data + allocation_size;
    }
    SplitPacketIdType PacketId()
    {
        RakAssert( data != NULL );
        return packetId;
    }
};


struct SplitPacketChannel
{
    /// Stamped when the channel is created and refreshed by every chunk that lands in
    /// it. Read by ReliabilityLayer::FreeStalledSplitPacketChannels to reap channels
    /// whose remaining chunks never arrive. Initialised here because the struct has no
    /// constructor and nothing else writes it before the first successful Add.
    CCTimeType lastUpdateTime = 0;

    SortedSplittedPackets splitPacketList;

    // This is here for progress notifications, since progress notifications return the first packet data, if available
    InternalPacket* firstPacket;
};

// Helper class
struct BPSTracker
{
    BPSTracker();
    ~BPSTracker();
    void Reset( const char* file, unsigned int line );
    /// Values pushed at the time of the newest entry add to it, so a burst of Messages
    /// applied in one update cycle is one entry for ClearExpired1 to pop, not one each.
    inline void Push1( CCTimeType time, uint64_t value1 )
    {
        if( !dataQueue.empty() && dataQueue.back().time == time )
            dataQueue.back().value1 += value1;
        else
            dataQueue.push_back( TimeAndValue2( time, value1 ) );
        total1 += value1;
        lastSec1 += value1;
    }
    inline uint64_t GetBPS1( CCTimeType time )
    {
        (void)time;
        return lastSec1;
    }
    inline uint64_t GetBPS1Threadsafe( CCTimeType time )
    {
        (void)time;
        return lastSec1;
    }
    uint64_t GetTotal1( void ) const;

    struct TimeAndValue2
    {
        TimeAndValue2();
        ~TimeAndValue2();
        TimeAndValue2( CCTimeType t, uint64_t v1 );
        uint64_t value1;
        CCTimeType time;
    };

    uint64_t total1, lastSec1;
    std::deque<TimeAndValue2> dataQueue;
    void ClearExpired1( CCTimeType time );
};

class ReliabilityLayer;

/// The Peer-wide byte budget over what the reliability layers of every connection hold for
/// their Systems: RELIABILITY_LAYER_PEER_BYTE_BUDGET. See ADR-0005.
///
/// A layer charges it after its own per-connection budget, and before allocating. When a
/// charge would take the total over the limit, the connection holding the most bytes is
/// closed - which may be the one asking - until the charge fits or the asker is gone.
///
/// Charges, releases and the choice of connection to close all happen on the thread that
/// runs HandleSocketReceiveFromConnectedPlayer and Update, as every other piece of layer
/// state does. The total and the counters are atomic anyway: a layer releases its charges
/// when it is reset, which Shutdown does on the application's thread.
class ReliabilityBufferBudget
{
public:
    explicit ReliabilityBufferBudget( uint64_t limit = RELIABILITY_LAYER_PEER_BYTE_BUDGET );

    /// Attach \a layer, so it charges this budget and may be closed to make room in it.
    /// RakPeer attaches every slot of remoteSystemList once, when it allocates them.
    void Attach( ReliabilityLayer* layer );

    /// Detach every layer. Call before the layers or this budget are destroyed.
    void DetachAll( void );

    /// Bytes currently held across every attached layer.
    uint64_t GetBytesHeld( void ) const { return bytesHeld.load(); }

    /// Connections closed at their own per-connection budget, over this budget's lifetime.
    uint64_t GetConnectionBudgetCloses( void ) const { return connectionBudgetCloses.load(); }

    /// Connections closed to keep the total under this budget, over its lifetime.
    uint64_t GetPeerBudgetCloses( void ) const { return peerBudgetCloses.load(); }

private:
    friend class ReliabilityLayer;

    /// Charge \a bytes for \a requester, closing the heaviest connection until they fit.
    /// \retval false \a requester was the one closed, and nothing was charged.
    bool Reserve( ReliabilityLayer* requester, uint64_t bytes );
    void Release( uint64_t bytes );

    const uint64_t limit;
    std::atomic<uint64_t> bytesHeld;
    std::atomic<uint64_t> connectionBudgetCloses;
    std::atomic<uint64_t> peerBudgetCloses;
    std::vector<ReliabilityLayer*> layers;
};

/// Datagram reliable, ordered, unordered and sequenced sends.  Flow control.  Message splitting, reassembly, and coalescence.
class ReliabilityLayer //<ReliabilityLayer>
{
public:
    // Constructor
    ReliabilityLayer();

    // Destructor
    ~ReliabilityLayer();

    /// Resets the layer for reuse
    void Reset( bool resetVariables, int MTUSize );

    /// Set the time, in MS, to use before considering ourselves disconnected after not being able to deliver a reliable packet
    /// Default time is 10,000 or 10 seconds in release and 30,000 or 30 seconds in debug.
    /// \param[in] time Time, in MS
    void SetTimeoutTime( RakNet::TimeMS time );

    /// Returns the value passed to SetTimeoutTime. or the default if it was never called
    /// \param[out] the value passed to SetTimeoutTime
    RakNet::TimeMS GetTimeoutTime( void );

    /// Packets are read directly from the socket layer and skip the reliability layer because unconnected players do not use the reliability layer
    /// This function takes packet data after a player has been confirmed as connected.
    /// \param[in] buffer The socket data
    /// \param[in] length The length of the socket data
    /// \param[in] systemAddress The player that this data is from
    /// \param[in] messageHandlerList A list of registered plugins
    /// \param[in] MTUSize maximum datagram size
    /// \retval true Success
    /// \retval false Modified packet
    bool HandleSocketReceiveFromConnectedPlayer(
        const char* buffer, unsigned int length, SystemAddress& systemAddress, std::vector<PluginInterface2*>& messageHandlerList, int MTUSize,
        RakNetSocket2* s, CCTimeType timeRead, BitStream& updateBitStream );

    /// This allocates bytes and writes a user-level message to those bytes.
    /// \param[out] data The message
    /// \return Returns number of BITS put into the buffer
    BitSize_t Receive( unsigned char** data );

    /// Puts data on the send queue
    /// \param[in] data The data to send
    /// \param[in] numberOfBitsToSend The length of \a data in bits
    /// \param[in] priority The priority level for the send
    /// \param[in] reliability The reliability type for the send
    /// \param[in] orderingChannel 0 to 31.  Specifies what channel to use, for relational ordering and sequencing of packets.
    /// \param[in] makeDataCopy If true \a data will be copied.  Otherwise, only a pointer will be stored.
    /// \param[in] MTUSize maximum datagram size
    /// \param[in] currentTime Current time, as per RakNet::GetTimeMS()
    /// \param[in] receipt This number will be returned back with ID_SND_RECEIPT_ACKED or ID_SND_RECEIPT_LOSS and is only returned with the reliability types that contain RECEIPT in the name
    /// \return True or false for success or failure.
    bool Send( char* data, BitSize_t numberOfBitsToSend, PacketPriority priority, PacketReliability reliability, unsigned char orderingChannel, bool makeDataCopy, int MTUSize, CCTimeType currentTime, uint32_t receipt );

    /// Call once per game cycle.  Handles internal lists and actually does the send.
    /// \param[in] s the communication  end point
    /// \param[in] systemAddress The Unique Player Identifier who shouldhave sent some packets
    /// \param[in] MTUSize maximum datagram size
    /// \param[in] time current system time
    /// \param[in] maxBitsPerSecond if non-zero, enforces that outgoing bandwidth does not exceed this amount
    /// \param[in] messageHandlerList A list of registered plugins
    void Update( RakNetSocket2* s, SystemAddress& systemAddress, int MTUSize, CCTimeType time,
                 unsigned bitsPerSecondLimit,
                 std::vector<PluginInterface2*>& messageHandlerList,
                 BitStream& updateBitStream );

    /// Were you ever unable to deliver a packet despite retries?
    /// \return true means the connection has been lost.  Otherwise not.
    bool IsDeadConnection( void ) const;

    /// Causes IsDeadConnection to return true
    void KillConnection( void );

    /// Get Statistics
    /// \return A pointer to a static struct, filled out with current statistical information.
    RakNetStatistics* GetStatistics( RakNetStatistics* rns );

    ///Are we waiting for any data to be sent out or be processed by the player?
    bool IsOutgoingDataWaiting( void );
    bool AreAcksWaiting( void );

    // Set outgoing lag and packet loss properties
    void ApplyNetworkSimulator( double _maxSendBPS, RakNet::TimeMS _minExtraPing, RakNet::TimeMS _extraPingVariance );

    void SetSplitMessageProgressInterval( int interval );
    void SetUnreliableTimeout( RakNet::TimeMS timeoutMS );
    /// Has a lot of time passed since the last ack
    bool AckTimeout( RakNet::Time curTime );
    CCTimeType GetNextSendTime( void ) const;
    CCTimeType GetTimeBetweenPackets( void ) const;
    RakNet::TimeMS GetTimeLastDatagramArrived( void ) const
    {
        return timeLastDatagramArrived;
    }

    /// Whether the far side is a Half-open System, one that has not finished the connection
    /// handshake. A Half-open System may send only its connection request, which is one
    /// unsplit RELIABLE message, so while this is set every split chunk and every ordered or
    /// sequenced message is dropped before reassembly or ordering could hold it (ADR-0005,
    /// point 6). Anything else is passed up for RakPeer to judge. RakPeer sets this before
    /// every datagram it hands over.
    void SetHalfOpen( bool isHalfOpen ) { halfOpen = isHalfOpen; }

    /// The per-connection byte budget. Defaults to RELIABILITY_LAYER_CONNECTION_BYTE_BUDGET,
    /// which RakPeer never changes; this exists so the budget can be exercised without
    /// buffering tens of megabytes. Not reset by Reset.
    void SetConnectionByteBudget( uint64_t bytes ) { connectionByteBudget = bytes; }

    /// Bytes this layer holds against its budgets. See
    /// RakNetStatistics::bytesHeldForReassemblyAndOrdering.
    uint64_t GetBytesHeld( void ) const { return heldBytes; }

    /// True once after a byte budget closed this connection, false otherwise. The layer has
    /// already freed what it held and drops everything the System sends from here on; the
    /// caller reports the close and tells the System. See ADR-0005.
    bool TakeClosedOverBudget( void );

private:
    friend class ReliabilityBufferBudget;

    /// Charge \a bytes against both byte budgets before holding something that size.
    /// \retval false Not charged; the caller must free what it was about to hold. Either the
    /// data was dropped as unreliable, or this connection was closed and has already freed
    /// everything else it held - check closedOverBudget before touching any held state.
    bool ChargeHeldBytes( uint64_t bytes, PacketReliability reliability );
    void ReleaseHeldBytes( uint64_t bytes );

    /// Close this connection at a byte budget: free every split channel, ordering heap and
    /// undelivered Message, and drop what the System sends from now on.
    void CloseOverBudget( bool atPeerBudget );

    /// Free every split packet channel and ordering heap entry, releasing their charges.
    void FreeHeldReceiveBuffers( void );

    /// What holding \a internalPacket costs against the budgets: its record and its data.
    static uint64_t HeldPacketCost( const InternalPacket* internalPacket );

    /// What holding \a internalPacket in an ordering heap costs.
    static uint64_t OrderingHeapEntryCost( const InternalPacket* internalPacket );

    /// What a split packet channel costs before any chunk lands in it.
    static uint64_t EmptySplitPacketChannelCost( SplitPacketIndexType splitPacketCount );

    /// What \a splitPacketChannel costs with the chunks it holds.
    static uint64_t SplitPacketChannelCost( SplitPacketChannel* splitPacketChannel );

    /// Send the contents of a bitstream to the socket
    /// \param[in] s The socket used for sending data
    /// \param[in] systemAddress The address and port to send to
    /// \param[in] bitStream The data to send.
    void SendBitStream( RakNetSocket2* s, SystemAddress& systemAddress, BitStream* bitStream, CCTimeType currentTime );

    ///Parse an internalPacket and create a bitstream to represent this data
    /// \return Returns number of bits used
    BitSize_t WriteToBitStreamFromInternalPacket( BitStream* bitStream, const InternalPacket* const internalPacket, CCTimeType curTime );


    /// Parse a bitstream and create an internal packet to represent this data
    InternalPacket* CreateInternalPacketFromBitStream( BitStream* bitStream, CCTimeType time );

    /// Does what the function name says
    unsigned RemovePacketFromResendListAndDeleteOlderReliableSequenced( const MessageNumberType messageNumber, CCTimeType time, std::vector<PluginInterface2*>& messageHandlerList, const SystemAddress& systemAddress );

    /// Acknowledge receipt of the packet with the specified messageNumber
    void SendAcknowledgementPacket( const DatagramSequenceNumberType messageNumber );

    /// This will return true if we should not send at this time
    bool IsSendThrottled( int MTUSize );

    /// We lost a packet
    void UpdateWindowFromPacketloss( CCTimeType time );

    /// Increase the window size
    void UpdateWindowFromAck( CCTimeType time );

    /// Parse an internalPacket and figure out how many header bits would be written.  Returns that number
    BitSize_t GetMaxMessageHeaderLengthBits( void );
    BitSize_t GetMessageHeaderLengthBits( const InternalPacket* const internalPacket );

    /// Returns true if newPacketOrderingIndex is older than the waitingForPacketOrderingIndex
    bool IsOlderOrderedPacket( OrderingIndexType newPacketOrderingIndex, OrderingIndexType waitingForPacketOrderingIndex );

    /// Split the passed packet into chunks under MTU_SIZE bytes (including headers) and save those new chunks
    /// Takes ownership of \a internalPacket and releases it.
    void SplitPacket( InternalPacket* internalPacket );

    /// Insert a packet into the split packet list
    /// \retval true \a internalPacket is now held by a live split packet channel, so a
    /// reassembly attempt for its splitPacketId is worth making.
    /// \retval false The chunk was rejected or could not be stored. \a internalPacket has
    /// been freed and there may be no channel for its splitPacketId; do not reassemble.
    bool InsertIntoSplitPacketList( InternalPacket* internalPacket, CCTimeType time );

    /// Take all split chunks with the specified splitPacketId and try to reconstruct a packet. If we can, allocate and return it.  Otherwise return 0
    InternalPacket* BuildPacketFromSplitPacketList( SplitPacketIdType splitPacketId, CCTimeType time );
    InternalPacket* BuildPacketFromSplitPacketList( SplitPacketChannel* splitPacketChannel, CCTimeType time );

    /// Free every chunk \a splitPacketChannel is holding and release its held bytes. The
    /// channel itself stays in splitPacketChannelList; EraseSplitPacketChannel does both.
    void FreeSplitPacketChannel( SplitPacketChannel* splitPacketChannel );

    /// How long a split packet channel may take no new chunk before it counts as stalled,
    /// in whatever unit CCTimeType is. Also the interval Update sweeps at, which is what
    /// bounds a stalled channel's lifetime at timeoutTime; see the call site.
    CCTimeType GetSplitPacketChannelStallTime( void ) const;

    /// Free every split packet channel that has been stalled for
    /// GetSplitPacketChannelStallTime. Called from Update on a rate limiter.
    void FreeStalledSplitPacketChannels( CCTimeType time );

    /// Creates a packet with the original's header fields. The original's data and split fields
    /// are not copied: data is null and dataBitLength is zero.
    InternalPacket* CreateInternalPacketCopy( InternalPacket* original, CCTimeType time );

    /// Inserts a packet into the resend list in order
    void InsertPacketIntoResendList( InternalPacket* internalPacket, CCTimeType time, bool firstResend, bool modifyUnacknowledgedBytes );

    /// Memory handling
    void FreeMemory( bool freeAllImmediately );

    /// Memory handling
    void FreeThreadSafeMemory( void );

    // Initialize the variables
    void InitializeVariables( void );

    /// How many elements are waiting to be resent?
    unsigned int GetResendListDataSize( void ) const;

    std::deque<InternalPacket*> outputQueue;
    int splitMessageProgressInterval;
    CCTimeType unreliableTimeout;

    struct MessageNumberNode
    {
        DatagramSequenceNumberType messageNumber;
        MessageNumberNode* next;
    };
    struct DatagramHistoryNode
    {
        DatagramHistoryNode() {}
        DatagramHistoryNode( MessageNumberNode* _head, CCTimeType ts )
        : head( _head )
        , timeSent( ts )
        {
        }
        MessageNumberNode* head;
        CCTimeType timeSent;
    };
    // Queue length is programmatically restricted to DATAGRAM_MESSAGE_ID_ARRAY_LENGTH
    // This is essentially an O(1) lookup to get a DatagramHistoryNode given an index
    // datagramHistory holds a linked list of MessageNumberNode.
    std::deque<DatagramHistoryNode> datagramHistory;

    struct UnreliableWithAckReceiptNode
    {
        UnreliableWithAckReceiptNode() {}
        UnreliableWithAckReceiptNode( DatagramSequenceNumberType _datagramNumber, uint32_t _sendReceiptSerial, RakNet::TimeUS _nextActionTime )
        : datagramNumber( _datagramNumber )
        , sendReceiptSerial( _sendReceiptSerial )
        , nextActionTime( _nextActionTime )
        {
        }
        DatagramSequenceNumberType datagramNumber;
        uint32_t sendReceiptSerial;
        RakNet::TimeUS nextActionTime;
    };
    std::vector<UnreliableWithAckReceiptNode> unreliableWithAckReceiptHistory;

    void RemoveFromDatagramHistory( DatagramSequenceNumberType index );
    MessageNumberNode* GetMessageNumberNodeByDatagramIndex( DatagramSequenceNumberType index, CCTimeType* timeSent );
    void AddFirstToDatagramHistory( DatagramSequenceNumberType datagramNumber, CCTimeType timeSent );
    MessageNumberNode* AddFirstToDatagramHistory( DatagramSequenceNumberType datagramNumber, DatagramSequenceNumberType messageNumber, CCTimeType timeSent );
    MessageNumberNode* AddSubsequentToDatagramHistory( MessageNumberNode* messageNumberNode, DatagramSequenceNumberType messageNumber );
    DatagramSequenceNumberType datagramHistoryPopCount;

    InternalPacket* resendBuffer[RESEND_BUFFER_ARRAY_LENGTH];
    InternalPacket* resendLinkedListHead;
    InternalPacket* unreliableLinkedListHead;
    void RemoveFromUnreliableLinkedList( InternalPacket* internalPacket );
    void AddToUnreliableLinkedList( InternalPacket* internalPacket );

    RakNet::TimeMS timeLastDatagramArrived;

    struct WeightedPacket
    {
        reliabilityHeapWeightType   uWeight;
        InternalPacket*             pPacket;
        bool operator()( const WeightedPacket& lhs, const WeightedPacket& rhs ) { return lhs.uWeight > rhs.uWeight; }
    };
    using WeightedPacketQueue = std::priority_queue<WeightedPacket, std::vector<WeightedPacket>, WeightedPacket>;
    WeightedPacketQueue outgoingPacketBuffer;
    reliabilityHeapWeightType outgoingPacketBufferNextWeights[NUMBER_OF_PRIORITIES];
    void InitHeapWeights( void );
    reliabilityHeapWeightType GetNextWeight( int priorityLevel );

    using SplitPacketChannelMap = std::map<SplitPacketIdType, std::unique_ptr<SplitPacketChannel>>;
    SplitPacketChannelMap splitPacketChannelList;

    /// Free every chunk the channel at \a it is holding, release its held bytes, then erase
    /// it from splitPacketChannelList. Returns the iterator after it.
    SplitPacketChannelMap::iterator EraseSplitPacketChannel( SplitPacketChannelMap::const_iterator it );

    MessageNumberType sendReliableMessageNumberIndex;
    MessageNumberType internalOrderIndex;
    bool deadConnection, cheater;
    SplitPacketIdType splitPacketId;
    RakNet::TimeMS timeoutTime; // How long to wait in MS before timing someone out
    RakNetStatistics statistics;

    // Algorithm for blending ordered and sequenced on the same channel:
    // 1. Each ordered message transmits OrderingIndexType orderedWriteIndex. There are NUMBER_OF_ORDERED_STREAMS independent values of these. The value
    //    starts at 0. Every time an ordered message is sent, the value increments by 1
    // 2. Each sequenced message contains the current value of orderedWriteIndex for that channel, and additionally OrderingIndexType sequencedWriteIndex.
    //    sequencedWriteIndex resets to 0 every time orderedWriteIndex increments. It increments by 1 every time a sequenced message is sent.
    // 3. The receiver maintains the next expected value for the orderedWriteIndex, stored in orderedReadIndex.
    // 4. As messages arrive:
    //    If a message has the current ordering index, and is sequenced, and is < the current highest sequence value, discard
    //    If a message has the current ordering index, and is sequenced, and is >= the current highest sequence value, return immediately
    //    If a message has a greater ordering index, and is sequenced or ordered, buffer it
    //    If a message has the current ordering index, and is ordered, buffer, then push off messages from buffer
    // 5. Pushing off messages from buffer:
    //    Messages in buffer are put in a minheap. The value of each node is calculated such that messages are returned:
    //    A. (lowest ordering index, lowest sequence index)
    //    B. (lowest ordering index, no sequence index)
    //    Messages are pushed off until the heap is empty, or the next message to be returned does not preserve the ordered index
    //    For an empty heap, the heap weight should start at the lowest value based on the next expected ordering index, to avoid variable overflow

    // Sender increments this by 1 for every ordered message sent
    OrderingIndexType orderedWriteIndex[NUMBER_OF_ORDERED_STREAMS];
    // Sender increments by 1 for every sequenced message sent. Resets to 0 when an ordered message is sent
    OrderingIndexType sequencedWriteIndex[NUMBER_OF_ORDERED_STREAMS];
    // Next expected index for ordered messages.
    OrderingIndexType orderedReadIndex[NUMBER_OF_ORDERED_STREAMS];
    // Highest value received for sequencedWriteIndex for the current value of orderedReadIndex on the same channel.
    OrderingIndexType highestSequencedReadIndex[NUMBER_OF_ORDERED_STREAMS];
    WeightedPacketQueue orderingHeaps[NUMBER_OF_ORDERED_STREAMS];
    OrderingIndexType heapIndexOffsets[NUMBER_OF_ORDERED_STREAMS];

    /// Memory-efficient receivedPackets algorithm:
    /// receivedPacketsBaseIndex is the packet number we are expecting
    /// Everything under receivedPacketsBaseIndex is a packet we already got
    /// Everything over receivedPacketsBaseIndex is stored in hasReceivedPacketQueue
    /// It stores the time to stop waiting for a particular packet number, where the packet number is receivedPacketsBaseIndex + the index into the queue
    /// If 0, we got got that packet.  Otherwise, the time to give up waiting for that packet.
    /// If we get a packet number where (receivedPacketsBaseIndex-packetNumber) is less than half the range of receivedPacketsBaseIndex then it is a duplicate
    /// Otherwise, it is a duplicate packet (and ignore it).
    std::deque<bool> hasReceivedPacketQueue;
    DatagramSequenceNumberType receivedPacketsBaseIndex;
    bool resetReceivedPackets;

    CCTimeType lastUpdateTime;
    CCTimeType timeBetweenPackets, nextSendTime;
    CCTimeType ackPingSum;
    unsigned char ackPingIndex;
    RemoteSystemTimeType remoteSystemTime;
    // Limit changes in throughput to once per ping - otherwise even if lag starts we don't know about it
    // In the meantime the connection is flooded and overrun.
    CCTimeType nextAllowedThroughputSample;
    bool bandwidthExceededStatistic;

    // If Update::maxBitsPerSecond > 0, then throughputCapCountdown is used as a timer to prevent sends for some amount of time after each send, depending on
    // the amount of data sent
    long long throughputCapCountdown;

    unsigned receivePacketCount;

#ifdef _DEBUG
    struct DataAndTime //<InternalPacket>
    {
        RakNetSocket2* s;
        char data[MAXIMUM_MTU_SIZE];
        unsigned int length;
        RakNet::TimeMS sendTime;
    };
    std::deque<std::unique_ptr<DataAndTime>> delayList;

    // Internet simulator
    double packetloss;
    RakNet::TimeMS minExtraPing, extraPingVariance;
    // Drives packet loss and ping variance. Seeded from the platform CSPRNG so connections
    // don't drop in lockstep. Only the network thread that owns this layer touches it.
    std::minstd_rand simulatorRandom;
#endif

    CCTimeType elapsedTimeSinceLastUpdate;


    CCRakNetSlidingWindow congestionManager;


    uint32_t unacknowledgedBytes;

    bool ResendBufferOverflow( void ) const;
    void ValidateResendList( void ) const;
    void ResetPacketsAndDatagrams( void );
    void PushPacket( CCTimeType time, InternalPacket* internalPacket, bool isReliable );
    void PushDatagram( void );
    bool TagMostRecentPushAsSecondOfPacketPair( void );
    void ClearPacketsAndDatagrams( void );
    void MoveToListHead( InternalPacket* internalPacket );
    void RemoveFromList( InternalPacket* internalPacket, bool modifyUnacknowledgedBytes );
    void AddToListTail( InternalPacket* internalPacket, bool modifyUnacknowledgedBytes );
    void PopListHead( bool modifyUnacknowledgedBytes );
    bool IsResendQueueEmpty( void ) const;
    void SendACKs( RakNetSocket2* s, SystemAddress& systemAddress, CCTimeType time, BitStream& updateBitStream );

    std::vector<InternalPacket*> packetsToSendThisUpdate;
    std::vector<bool> packetsToDeallocThisUpdate;
    // boundary is in packetsToSendThisUpdate, inclusive
    std::vector<unsigned int> packetsToSendThisUpdateDatagramBoundaries;
    std::vector<bool> datagramsToSendThisUpdateIsPair;
    std::vector<unsigned int> datagramSizesInBytes;
    BitSize_t datagramSizeSoFar;
    BitSize_t allDatagramSizesSoFar;
    double totalUserDataBytesAcked;
    CCTimeType timeOfLastContinualSend;
    CCTimeType timeToNextUnreliableCull;
    CCTimeType timeToNextSplitPacketChannelSweep;

    // This doesn't need to be a member, but I do it to avoid reallocations
    SequenceRanges<DatagramSequenceNumberType> incomingAcks;

    // Every 16 datagrams, we make sure the 17th datagram goes out the same update tick, and is the same size as the 16th
    int countdownToNextPacketPair;
    InternalPacket* AllocateInternalPacket( void );
    /// Free \a internalPacket's data, then the packet itself.
    void FreeInternalPacket( InternalPacket* internalPacket, const char* file, unsigned int line );
    /// Queue ID_SND_RECEIPT_ACKED or ID_SND_RECEIPT_LOSS for the user. If the receipt can't be
    /// allocated, notifyOutOfMemory is called and nothing is queued.
    void QueueReceipt( MessageID receiptId, uint32_t sendReceiptSerial );

    SequenceRanges<DatagramSequenceNumberType> acknowlegements;
    SequenceRanges<DatagramSequenceNumberType> NAKs;
    bool remoteSystemNeedsBAndAS;

    unsigned int GetMaxDatagramSizeExcludingMessageHeaderBytes( void );
    BitSize_t GetMaxDatagramSizeExcludingMessageHeaderBits( void );

    // ourOffset refers to a section within externallyAllocatedPtr. Do not deallocate externallyAllocatedPtr until all references are lost
    void AllocInternalPacketData( InternalPacket* internalPacket, InternalPacketRefCountedData** refCounter, unsigned char* externallyAllocatedPtr, unsigned char* ourOffset );
    // Set the data pointer to externallyAllocatedPtr, do not allocate
    void AllocInternalPacketData( InternalPacket* internalPacket, unsigned char* externallyAllocatedPtr );
    // Allocate new
    void AllocInternalPacketData( InternalPacket* internalPacket, unsigned int numBytes, bool allowStack, const char* file, unsigned int line );
    void FreeInternalPacketData( InternalPacket* internalPacket, const char* file, unsigned int line );

    BPSTracker bpsMetrics[RNS_PER_SECOND_METRICS_COUNT];
    CCTimeType lastBpsClear;

    // Byte budgets, ADR-0005. connectionByteBudget and peerBudget are configuration and
    // survive Reset; the rest is per connection.
    uint64_t connectionByteBudget;
    ReliabilityBufferBudget* peerBudget;
    uint64_t heldBytes;
    bool halfOpen;
    bool closedOverBudget;
    bool closedOverBudgetUnreported;

};

} // namespace RakNet
