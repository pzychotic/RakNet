#include "ConnectionWaits.h"
#include "RakNetStringMakers.h"
#include "RawSystem.h"

#include "BitStream.h"
#include "MessageIdentifiers.h"
#include "RakPeer.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <vector>

/*
Pins what a Peer does with an ID_CONNECTION_ATTEMPT_FAILED that a connected System sends.

A Peer generates that ID only for itself, and no conforming System sends it, but the first
byte of a Message is whatever the far side put there. The Message is dropped, and the ones
that System sent after it are delivered in the same update cycle, over a connection that
stays open. Under LeakSanitizer the case also fails if the dropped Message is not freed.

The network thread is let through one update cycle at a time, so a Message left waiting
for the next cycle is missing rather than a few milliseconds late.

RakPeerInterface functions explicitly tested:

    Receive

Exercised indirectly by getting to that point: Startup, SetMaximumIncomingConnections,
SetUserUpdateThread, GetConnectionState, DeallocatePacket.
*/

using namespace RakNet;

namespace {

// Hang guard for every wait below, not a settle time: each normally ends within a few
// milliseconds.
constexpr TimeMS kWaitBudgetMs = 10000;

constexpr uint64_t kRawSystemGuid = 0x00ABCDEF87654321ull;

constexpr MessageID kUserMessageId = ID_USER_PACKET_ENUM + 1;

/// A RakPeer that shows how many datagrams wait for its network thread, which is protected
/// in RakPeer.
///
/// Built directly rather than through PeerScope, which hands out RakPeerInterface only.
class ObservedPeer : public RakPeer
{
public:
    ~ObservedPeer() override
    {
        // The Peer's threads make virtual calls on it, so they have to be gone before this
        // part of the object is. ~RakPeer's own Shutdown is then a no-op.
        Shutdown( 0 );
    }

    void Start()
    {
        SocketDescriptor socketDescriptor( 0, "127.0.0.1" );
        REQUIRE( Startup( 1, &socketDescriptor, 1 ) == RAKNET_STARTED );
        SetMaximumIncomingConnections( 1 );
    }

    size_t BufferedDatagrams()
    {
        std::lock_guard<std::mutex> guard( bufferedPacketsQueueMutex );
        return bufferedPacketsQueue.size();
    }
};

/// Stops a Peer's network thread between two update cycles, and lets it through one at a
/// time. Declared after the Peer it holds, so it lets go before the Peer shuts down.
class UpdateCycleStepper
{
public:
    explicit UpdateCycleStepper( RakPeerInterface* peer )
    : m_peer( peer )
    {
        peer->SetUserUpdateThread( &UpdateCycleStepper::Callback, this );
        std::unique_lock<std::mutex> lock( m_mutex );
        WaitForArrival( lock, 1 );
    }

    ~UpdateCycleStepper()
    {
        {
            std::lock_guard<std::mutex> guard( m_mutex );
            m_letGo = true;
            m_changed.notify_all();
        }
        m_peer->SetUserUpdateThread( nullptr, nullptr );
    }

    /// Runs exactly one update cycle, and returns once it has finished.
    void RunOneCycle()
    {
        std::unique_lock<std::mutex> lock( m_mutex );
        const int nextArrival = m_arrivals + 1;
        ++m_cyclesAllowed;
        m_changed.notify_all();
        WaitForArrival( lock, nextArrival );
    }

private:
    void WaitForArrival( std::unique_lock<std::mutex>& lock, int arrival )
    {
        REQUIRE( m_changed.wait_for( lock, std::chrono::milliseconds( kWaitBudgetMs ), [&] { return m_arrivals >= arrival; } ) );
    }

    /// Called at the start of every update cycle.
    static void Callback( RakPeerInterface*, void* data )
    {
        UpdateCycleStepper* stepper = static_cast<UpdateCycleStepper*>( data );
        std::unique_lock<std::mutex> lock( stepper->m_mutex );
        ++stepper->m_arrivals;
        stepper->m_changed.notify_all();
        stepper->m_changed.wait( lock, [stepper] { return stepper->m_letGo || stepper->m_cyclesAllowed > 0; } );
        if( stepper->m_letGo == false )
            --stepper->m_cyclesAllowed;
    }

    RakPeerInterface* m_peer;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    int m_arrivals = 0;
    int m_cyclesAllowed = 0;
    bool m_letGo = false;
};

} // namespace

TEST_CASE( "An ID_CONNECTION_ATTEMPT_FAILED from a connected System is dropped and the next Message arrives in the same update cycle", "[network][memory]" )
{
    ObservedPeer server;
    server.Start();
    RawSystemHarness::RawSystem rawSystem( ConnectionWaits::LoopbackAddressOf( &server ), kRawSystemGuid );
    rawSystem.CompleteConnection( &server );

    UpdateCycleStepper stepper( &server );
    ConnectionWaits::Drain( &server );
    REQUIRE( server.BufferedDatagrams() == 0 );

    // Both in one datagram, so one update cycle has them both.
    const unsigned char attemptFailed = ID_CONNECTION_ATTEMPT_FAILED;
    const unsigned char userMessage = kUserMessageId;
    ReliabilityLayerHarness::WireMessage first;
    first.isSplit = false;
    first.payloadData = &attemptFailed;
    ReliabilityLayerHarness::WireMessage second;
    second.isSplit = false;
    second.payloadData = &userMessage;
    rawSystem.SendMessages( { first, second } );
    REQUIRE( ConnectionWaits::WaitUntil( [&] { return server.BufferedDatagrams() == 1; }, kWaitBudgetMs ) );

    stepper.RunOneCycle();

    // As names, because Catch2 prints a MessageID as a raw character.
    std::vector<std::string> received;
    for( Packet* packet = server.Receive(); packet != nullptr; packet = server.Receive() )
    {
        received.push_back( MessageIdName( packet->data[0] ) );
        server.DeallocatePacket( packet );
    }
    CHECK( received == std::vector<std::string>{ MessageIdName( kUserMessageId ) } );
    CHECK( server.GetConnectionState( RakNetGUID( kRawSystemGuid ) ) == IS_CONNECTED );
}
