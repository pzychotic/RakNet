/*
 *  Copyright (c) 2014, Oculus VR, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "CommandParserInterface.h"
#include "TransportInterface.h"
#include <string.h>
#include "RakAssert.h"
#include <stdio.h>


#if defined( _WIN32 )
// IP_DONTFRAGMENT is different between winsock 1 and winsock 2.  Therefore, Winsock2.h must be linked againt Ws2_32.lib
// winsock.h must be linked against WSock32.lib.  If these two are mixed up the flag won't work correctly
#include <winsock2.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#endif

#include "EqualsIgnoringAsciiCase.h"

namespace RakNet {

bool CommandParserInterface::CommandNameLess::operator()( std::string_view lhs, std::string_view rhs ) const
{
    return LessIgnoringAsciiCase( lhs, rhs );
}

CommandParserInterface::CommandParserInterface() {}
CommandParserInterface::~CommandParserInterface() {}

void CommandParserInterface::ParseConsoleString( char* str, const char delineator, unsigned char delineatorToggle, unsigned* numParameters, char** parameterList, unsigned parameterListLength )
{
    unsigned strIndex, parameterListIndex;
    unsigned strLen;
    bool replaceDelineator = true;

    strLen = (unsigned)strlen( str );

    // Replace every instance of delineator, \n, \r with 0
    for( strIndex = 0; strIndex < strLen; strIndex++ )
    {
        if( str[strIndex] == delineator && replaceDelineator )
            str[strIndex] = 0;

        if( str[strIndex] == '\n' || str[strIndex] == '\r' )
            str[strIndex] = 0;

        if( str[strIndex] == delineatorToggle )
        {
            str[strIndex] = 0;
            replaceDelineator = !replaceDelineator;
        }
    }

    // Fill up parameterList starting at each non-0
    for( strIndex = 0, parameterListIndex = 0; strIndex < strLen; )
    {
        if( str[strIndex] != 0 )
        {
            parameterList[parameterListIndex] = str + strIndex;
            parameterListIndex++;
            RakAssert( parameterListIndex < parameterListLength );
            if( parameterListIndex >= parameterListLength )
                break;

            strIndex++;
            while( str[strIndex] != 0 && strIndex < strLen )
                strIndex++;
        }
        else
            strIndex++;
    }

    parameterList[parameterListIndex] = 0;
    *numParameters = parameterListIndex;
}
void CommandParserInterface::SendCommandList( TransportInterface* transport, const SystemAddress& systemAddress )
{
    if( !commandList.empty() )
    {
        const char* separator = "";
        for( const auto& [name, rc] : commandList )
        {
            transport->Send( systemAddress, "%s%s", separator, rc.command );
            separator = ", ";
        }
        transport->Send( systemAddress, "\r\n" );
    }
    else
        transport->Send( systemAddress, "No registered commands\r\n" );
}
void CommandParserInterface::RegisterCommand( unsigned char parameterCount, const char* command, const char* commandHelp )
{
    RegisteredCommand rc;
    rc.command = command;
    rc.commandHelp = commandHelp;
    rc.parameterCount = parameterCount;
    // A name registered twice, in any case, keeps its first registration.
    const bool inserted = commandList.try_emplace( command, rc ).second;
    RakAssert( inserted );
    (void)inserted;
}
bool CommandParserInterface::GetRegisteredCommand( const char* command, RegisteredCommand* rc )
{
    const auto it = commandList.find( command );
    if( it == commandList.end() )
        return false;
    *rc = it->second;
    return true;
}
void CommandParserInterface::OnTransportChange( TransportInterface* transport )
{
    (void)transport;
}
void CommandParserInterface::OnNewIncomingConnection( const SystemAddress& systemAddress, TransportInterface* transport )
{
    (void)systemAddress;
    (void)transport;
}
void CommandParserInterface::OnConnectionLost( const SystemAddress& systemAddress, TransportInterface* transport )
{
    (void)systemAddress;
    (void)transport;
}
void CommandParserInterface::ReturnResult( bool res, const char* command, TransportInterface* transport, const SystemAddress& systemAddress )
{
    if( res )
        transport->Send( systemAddress, "%s returned true.\r\n", command );
    else
        transport->Send( systemAddress, "%s returned false.\r\n", command );
}
void CommandParserInterface::ReturnResult( int res, const char* command, TransportInterface* transport, const SystemAddress& systemAddress )
{
    transport->Send( systemAddress, "%s returned %i.\r\n", command, res );
}
void CommandParserInterface::ReturnResult( const char* command, TransportInterface* transport, const SystemAddress& systemAddress )
{
    transport->Send( systemAddress, "Successfully called %s.\r\n", command );
}
void CommandParserInterface::ReturnResult( char* res, const char* command, TransportInterface* transport, const SystemAddress& systemAddress )
{
    transport->Send( systemAddress, "%s returned %s.\r\n", command, res );
}
void CommandParserInterface::ReturnResult( SystemAddress res, const char* command, TransportInterface* transport, const SystemAddress& systemAddress )
{
    char addr[SystemAddress::STRING_BUFFER_SIZE];
    systemAddress.ToString( false, addr );
    char addr2[SystemAddress::STRING_BUFFER_SIZE];
    res.ToString( false, addr2 );
    transport->Send( systemAddress, "%s returned %s %s:%i\r\n", command, addr, addr2, res.GetPort() );
}

} // namespace RakNet
