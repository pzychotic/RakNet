#include "RakNetTypes.h"
#include "WinsockScope.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>

/*
Formatting only: no sockets, no peers, nothing that sleeps. SystemAddress::ToString
is pure string assembly over a stored sockaddr, and it is the accessor almost every
log line and every Catch2 failure message in this suite goes through, so it is worth
pinning down on its own rather than only through the network tests.

The regression these cover: ToString( true, dest ) once wrote the port at dest[0],
over the IP it had just written, so "192.168.1.5|1234" came out as "1234".

Nothing here opens a socket, but the conversions underneath do: the two-argument
SystemAddress constructor reaches inet_addr and ToString reaches inet_ntoa, both of
which Winsock documents as requiring WSAStartup. There is no peer to hold it, so each
test holds a WinsockScope rather than relying on the two functions happening to work
uninitialised.
*/

using namespace RakNet;

namespace {

using AddressBuffer = char[SystemAddress::STRING_BUFFER_SIZE];

#if RAKNET_SUPPORT_IPV6 == 1

// What ToString( writePort, dest ) writes, checking that it stays within
// STRING_BUFFER_SIZE.
std::string WrittenBy( const SystemAddress& address, bool writePort )
{
    constexpr size_t kGuardSize = 64;
    constexpr char kUnwritten = '#';
    char dest[SystemAddress::STRING_BUFFER_SIZE + kGuardSize];
    std::memset( dest, kUnwritten, sizeof( dest ) );
    address.ToString( writePort, dest );

    const std::string guard( dest + SystemAddress::STRING_BUFFER_SIZE, kGuardSize );
    CHECK( guard == std::string( kGuardSize, kUnwritten ) );
    return dest;
}

#endif

} // namespace

TEST_CASE( "SystemAddress::ToString appends the port after the IP", "[address]" )
{
    WinsockScope winsock;
    const SystemAddress address( "192.168.1.5", 1234 );

    AddressBuffer dest = {};
    address.ToString( true, dest );

    CHECK( std::strcmp( dest, "192.168.1.5|1234" ) == 0 );
}

TEST_CASE( "SystemAddress::ToString omits the port when asked to", "[address]" )
{
    WinsockScope winsock;
    const SystemAddress address( "192.168.1.5", 1234 );

    AddressBuffer dest = {};
    address.ToString( false, dest );

    CHECK( std::strcmp( dest, "192.168.1.5" ) == 0 );
}

TEST_CASE( "SystemAddress::ToString honours the delineator argument", "[address]" )
{
    WinsockScope winsock;
    const SystemAddress address( "192.168.1.5", 1234 );

    AddressBuffer dest = {};
    address.ToString( true, dest, '_' );

    CHECK( std::strcmp( dest, "192.168.1.5_1234" ) == 0 );
}

TEST_CASE( "SystemAddress::ToString writes the widest port in full", "[address]" )
{
    WinsockScope winsock;
    // 65535 is the longest the port can be, and the case a too-small end pointer
    // would truncate first.
    const SystemAddress address( "255.255.255.255", 65535 );

    AddressBuffer dest = {};
    address.ToString( true, dest );

    CHECK( std::strcmp( dest, "255.255.255.255|65535" ) == 0 );
}

TEST_CASE( "SystemAddress::ToString names the unassigned address", "[address]" )
{
    WinsockScope winsock;
    AddressBuffer dest = {};
    UNASSIGNED_SYSTEM_ADDRESS.ToString( true, dest );

    CHECK( std::strcmp( dest, "UNASSIGNED_SYSTEM_ADDRESS" ) == 0 );
}

TEST_CASE( "The static-buffer SystemAddress::ToString agrees with the caller-buffer one", "[address]" )
{
    WinsockScope winsock;
    const SystemAddress address( "192.168.1.5", 1234 );

    // Same code underneath; this is the overload most callers reach for, and the
    // one that carried the bug into RakPeer's logging.
    CHECK( std::strcmp( address.ToString(), "192.168.1.5|1234" ) == 0 );
    CHECK( std::strcmp( address.ToString( false ), "192.168.1.5" ) == 0 );
}

TEST_CASE( "AddressOrGUID::ToString forwards to the address it holds", "[address]" )
{
    WinsockScope winsock;
    const AddressOrGUID addressOrGuid( SystemAddress( "192.168.1.5", 1234 ) );

    AddressBuffer dest = {};
    addressOrGuid.ToString( true, dest );

    CHECK( std::strcmp( dest, "192.168.1.5|1234" ) == 0 );
}

TEST_CASE( "SystemAddress::ToString writes an IPv6 address with no zeros to compress", "[address]" )
{
#if RAKNET_SUPPORT_IPV6 == 1
    WinsockScope winsock;
    const SystemAddress address( "2001:db8:1234:5678:9abc:def0:1234:5678", 65535 );

    CHECK( WrittenBy( address, true ) == "2001:db8:1234:5678:9abc:def0:1234:5678|65535" );
    CHECK( WrittenBy( address, false ) == "2001:db8:1234:5678:9abc:def0:1234:5678" );
    CHECK( std::string( address.ToString() ) == "2001:db8:1234:5678:9abc:def0:1234:5678|65535" );
#else
    SKIP( "RAKNET_SUPPORT_IPV6 is 0, so SystemAddress has no AF_INET6 member." );
#endif
}

TEST_CASE( "SystemAddress::ToString writes the zone of a long link-local address", "[address]" )
{
#if RAKNET_SUPPORT_IPV6 == 1
    WinsockScope winsock;
    SystemAddress address( "fe80:1234:5678:9abc:def0:1234:5678:9abc", 65535 );
    // No interface has this index, so the zone is written as a number.
    address.address.addr6.sin6_scope_id = 4294967295u;

    CHECK( WrittenBy( address, true ) == "fe80:1234:5678:9abc:def0:1234:5678:9abc%4294967295|65535" );
    CHECK( WrittenBy( address, false ) == "fe80:1234:5678:9abc:def0:1234:5678:9abc%4294967295" );
    CHECK( std::string( address.ToString() ) == "fe80:1234:5678:9abc:def0:1234:5678:9abc%4294967295|65535" );
#else
    SKIP( "RAKNET_SUPPORT_IPV6 is 0, so SystemAddress has no AF_INET6 member." );
#endif
}
