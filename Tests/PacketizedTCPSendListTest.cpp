#include "ConnectionWaits.h"
#include "LoopbackTCP.h"
#include "PacketizedTCP.h"
#include "RakNetTypes.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

/*
Pins which part counts PacketizedTCP::SendList accepts.

It takes at most 512 parts. More, or a negative count, returns false and sends nothing. A
truncated list would deliver a message other than the one asked for, and a list passed on
whole would be read past the 512 entries copied from it.

A refused SendList is followed by a marker message on the same connection. TCP keeps the
order, so if the marker is the first message the server frames, the refused call sent
nothing before it, not even a header.
*/

using namespace RakNet;

namespace {

// Ports no other test uses. TCP, one per case.
constexpr unsigned short kTooManyPartsListenPort = 31111;
constexpr unsigned short kMostPartsListenPort = 31112;
constexpr unsigned short kNegativeCountListenPort = 31113;

// A client connected to a server, both PacketizedTCP, for the scope it is declared in.
class ConnectedPair
{
public:
    explicit ConnectedPair( unsigned short listenPort )
    {
        REQUIRE( server.Start( listenPort, 1 ) );
        REQUIRE( client.Start( 0, 0, 1 ) );
        serverAddress = client.Connect( "127.0.0.1", listenPort, true, AF_INET );
        REQUIRE( serverAddress != UNASSIGNED_SYSTEM_ADDRESS );
        REQUIRE( ConnectionWaits::WaitUntil( [&] { return server.HasNewIncomingConnection() != UNASSIGNED_SYSTEM_ADDRESS; }, LoopbackTCP::kWaitBudget ) );
    }

    ~ConnectedPair()
    {
        client.Stop();
        server.Stop();
    }

    ConnectedPair( const ConnectedPair& ) = delete;
    ConnectedPair& operator=( const ConnectedPair& ) = delete;

    // The client's SendList to the server, of one-byte parts that together spell bytes.
    // numParameters is separate so a case can pass a count that is not bytes' size.
    bool SendListOfBytes( const std::string& bytes, int numParameters )
    {
        std::vector<const char*> parts;
        for( const char& byte : bytes )
            parts.push_back( &byte );
        const std::vector<unsigned int> lengths( bytes.size(), 1 );
        return client.SendList( parts.data(), lengths.data(), numParameters, serverAddress, false );
    }

    void Send( const std::string& message )
    {
        client.Send( message.data(), (unsigned int)message.size(), serverAddress, false );
    }

    // The next message the server frames.
    std::string ReceiveMessage()
    {
        Packet* packet = 0;
        REQUIRE( ConnectionWaits::WaitUntil( [&] { return ( packet = server.Receive() ) != 0; }, LoopbackTCP::kWaitBudget ) );
        const std::string message( (const char*)packet->data, packet->length );
        server.DeallocatePacket( packet );
        return message;
    }

private:
    PacketizedTCP server;
    PacketizedTCP client;
    SystemAddress serverAddress;
};

// length letters, in an order that shows a part dropped, repeated or moved.
std::string Letters( size_t length )
{
    std::string letters;
    for( size_t i = 0; i < length; ++i )
        letters += (char)( 'a' + ( i + i / 26 ) % 26 );
    return letters;
}

const std::string kMarker = "marker";

} // namespace

TEST_CASE( "PacketizedTCP's SendList refuses 513 parts and sends nothing", "[packetizedtcp][network]" )
{
    ConnectedPair pair( kTooManyPartsListenPort );

    CHECK_FALSE( pair.SendListOfBytes( Letters( 513 ), 513 ) );

    pair.Send( kMarker );
    CHECK( pair.ReceiveMessage() == kMarker );
}

TEST_CASE( "PacketizedTCP's SendList delivers 512 parts as one message", "[packetizedtcp][network]" )
{
    ConnectedPair pair( kMostPartsListenPort );
    const std::string message = Letters( 512 );

    CHECK( pair.SendListOfBytes( message, 512 ) );
    CHECK( pair.ReceiveMessage() == message );

    // The stream is still framed after it.
    pair.Send( kMarker );
    CHECK( pair.ReceiveMessage() == kMarker );
}

TEST_CASE( "PacketizedTCP's SendList refuses a negative part count and sends nothing", "[packetizedtcp][network]" )
{
    ConnectedPair pair( kNegativeCountListenPort );

    CHECK_FALSE( pair.SendListOfBytes( Letters( 2 ), -1 ) );
    CHECK_FALSE( pair.SendListOfBytes( Letters( 2 ), -2 ) );

    pair.Send( kMarker );
    CHECK( pair.ReceiveMessage() == kMarker );
}
