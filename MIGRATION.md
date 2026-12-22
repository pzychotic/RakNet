# Migrating from stock RakNet 4.081

This fork modernized the core of RakNet 4.081 to C++17. This document is written for someone
who has a working 4.081 integration and wants to move it onto this fork. It is not a
changelog. Each entry says what stock did, what this fork does, and what to do about it.

**The short version:** the core wire protocol is byte-identical to stock 4.081, and this
fork interoperates with a stock 4.081 peer. The one wire-visible change by intent is
confined to a single RPC4 error payload that stock 4.081 could not parse anyway. One
reader-side difference, how an empty `std::string` is read back, is described under break
3; it fixes a bug stock had, and it cannot reach the core protocol.

The [breaks to the core API](#breaks-to-the-core-api) are the ones nearly every integration
meets. [Also removed](#also-removed) lists what is simply gone. The sections after it change
behaviour, mostly at runtime, and each says when it can also stop a build.

- [What did not change: the core protocol](#what-did-not-change-the-core-protocol)
- [Breaks to the core API](#breaks-to-the-core-api)
- [Also removed](#also-removed)
- [`RakAssert` follows `NDEBUG`](#rakassert-follows-ndebug)
- [Fixed numeric constants are `RakNet::` constants](#fixed-numeric-constants-are-raknet-constants)
- [Exceptions and out-of-memory](#exceptions-and-out-of-memory)
- [Limits that stock did not have](#limits-that-stock-did-not-have)
- [Plugins that act only on Solicited or Designated messages](#plugins-that-act-only-on-solicited-or-designated-messages)
- [`Receive` and plugin calls must not overlap](#receive-and-plugin-calls-must-not-overlap)
- [Getters answer only for open connections](#getters-answer-only-for-open-connections)
- [Replacing a callback waits for the old one](#replacing-a-callback-waits-for-the-old-one)
- [Timestamped Messages arrive shifted](#timestamped-messages-arrive-shifted)
- [Router2 and UDPForwarder do what they promised](#router2-and-udpforwarder-do-what-they-promised)
- [`ConnectWithSocket` refuses a host it can't resolve](#connectwithsocket-refuses-a-host-it-cant-resolve)
- [Calls given a host that doesn't parse send nothing](#calls-given-a-host-that-doesnt-parse-send-nothing)
- [`TCPInterface::Start` fails when it can't listen](#tcpinterfacestart-fails-when-it-cant-listen)
- [A non-blocking `TCPInterface::Connect` returns the address it is connecting to](#a-non-blocking-tcpinterfaceconnect-returns-the-address-it-is-connecting-to)
- [`SystemAddress::ToString` needs a 68-byte buffer](#systemaddresstostring-needs-a-68-byte-buffer)
- [`SystemAddress` compares and sorts IPv6 addresses correctly](#systemaddress-compares-and-sorts-ipv6-addresses-correctly)
- [Numbers in strings are read whole](#numbers-in-strings-are-read-whole)
- [`BitStream` reads warn when their result is ignored](#bitstream-reads-warn-when-their-result-is-ignored)
- [`Startup` and `Connect` results warn when ignored](#startup-and-connect-results-warn-when-ignored)
- [`RakPeerInterface` failure results warn when ignored](#rakpeerinterface-failure-results-warn-when-ignored)
- [Plugin and TCP failure results warn when ignored](#plugin-and-tcp-failure-results-warn-when-ignored)

## What did *not* change: the core protocol

This is the claim you most need and are least likely to believe, so here is the evidence
rather than the assertion.

**Protocol version is still 6.** `RAKNET_PROTOCOL_VERSION` in `Source/RakNetVersion.h` is
unchanged. It is exchanged during the connection handshake, and a mismatch is what produces
`ID_INCOMPATIBLE_PROTOCOL_VERSION`. A stock 4.081 peer and a peer built from this fork
agree on it.

**All 147 `ID_*` enumerators are unchanged and in the same order.**
`Source/MessageIdentifiers.h` declares 12 `OutOfBandIdentifiers` and 135
`DefaultMessageIDTypes` — 147 in total, ending at `ID_USER_PACKET_ENUM`. Extracting the
enumerator sequence from the pre-modernization tree and from this one yields two identical
lists. Nothing was inserted, removed, or reordered, so no message id shifted — including
`ID_USER_PACKET_ENUM`, which is where your own ids start. This survived the plugin deletion
below intact: the ids belonging to deleted plugins are still declared, still in place,
holding their numbering.

**The serialization call sequences in `RakPeer.cpp` and `ReliabilityLayer.cpp` are
identical.** These two files are where the core protocol is actually written and read — the
connection handshake, pings, and the datagram header and message framing in
`DatagramHeaderFormat` and `InternalPacket`. Extracting every `Write`, `Read`,
`WriteCompressed`, `ReadCompressed`, `WriteBits`, `ReadBits`, `WriteAlignedBytes`,
`ReadAlignedBytes`, `WriteDelta`, `ReadDelta`, `AlignWriteToByteBoundary`,
`AlignReadToByteBoundary`, `IgnoreBytes` and `IgnoreBits` call from both revisions gives
two identical sequences, matching on argument text and not merely on the method names.
Counting only live calls — that is, discarding everything after a `//` on each line first
— there are 160 in `RakPeer.cpp` and 59 in `ReliabilityLayer.cpp`, the same before and
after. Count *without* discarding comments and `ReliabilityLayer.cpp` gives 72 before and
70 after; those two lost entries are commented-out calls that went with their comments,
and they are the only difference the comparison turns up at all.

**The StringCompressor wire form is unchanged for the default language.** The per-language
Huffman trees were removed and `EncodeString`/`DecodeString` lost their `languageId`
parameter, but the surviving tree is generated from the same 256-entry
`englishCharacterFrequencies` table, value for value, and the encode path still writes a
compressed `uint32` bit length followed by that many bits. `languageId` defaulted to 0
everywhere in stock, so anything that used the default — which is everything in stock's own
core — produces identical bytes. If you registered a *non-default* language tree with
`GenerateTreeFromStrings` and passed a non-zero `languageId`, that facility is gone and
there is no replacement.

Core RakNet does not serialize strings on the wire at all: neither `RakPeer.cpp` nor
`ReliabilityLayer.cpp` contains a single length-prefixed or compressed string write. Every
string on the wire belongs to a plugin or to your own code. That is why breaks 3, 4 and 5
below, which are all about strings, cannot reach the core protocol.

## Breaks to the core API

These change the API that ordinary RakNet code calls. Every one but break 5 is source-only.

| # | Break | Kind |
|---|-------|------|
| 1 | Everything moved into `namespace RakNet` | Source only |
| 2 | `DataStructures::List` gone from public signatures | Source only |
| 3 | `RakString` / `RakWString` replaced by `std::string` | Source only |
| 4 | `BitStream` rejects raw character buffers | Source only |
| 5 | `ID_RPC_REMOTE_ERROR`'s payload is length-prefixed | **Wire-visible** |
| 6 | `Connect` and `ConnectWithSocket` lost their `PublicKey*` | Source only |
| 7 | `StatisticsToString` returns a `std::string` | Source only |

### 1. Everything moved into `namespace RakNet`

**Source break.** Most of RakNet was already in `namespace RakNet` in stock 4.081. A
handful of headers were not, and they are now: `MessageIdentifiers.h`, `PacketPriority.h`,
`DR_SHA1.h`, `SuperFastHash.h`, `WSAStartupSingleton.h`, and
`HuffmanEncodingTreeNode.h` (stock's `DS_HuffmanEncodingTreeNode.h`).

The two that matter to ordinary code are `PacketPriority` and `PacketReliability`, which
were global enums and are now `RakNet::PacketPriority` and `RakNet::PacketReliability`.
Their enumerators — `HIGH_PRIORITY`, `RELIABLE_ORDERED`, and the rest — moved with them.
So did every `ID_*` enumerator in `MessageIdentifiers.h`.

The `DataStructures` namespace is gone. Every container it held was removed or replaced
(see [Also removed](#also-removed)). `HuffmanEncodingTree`, the one class that stayed, was
already `RakNet::HuffmanEncodingTree` and now lives in `HuffmanEncodingTree.h`. No header
keeps the `DS_` prefix.

#### What to do

Add `using namespace RakNet;` in the translation units that need it, or qualify. If you
already had `using namespace RakNet;` — which stock's own samples did — you will not notice
this break at all.

Watch for one thing a `using` directive will not fix: a forward declaration of a RakNet
type at global scope, such as `class RakPeerInterface;` or `enum PacketPriority : int;`,
now declares a *different* type. Include the header instead.

### 2. `DataStructures::List` disappeared from public signatures

**Source break.** `DS_List.h` no longer exists. `DataStructures::List` was a hand-rolled
dynamic array with `Size()`, `Insert()`, `Push()` and `operator[]`; every use of it is now
`std::vector`.

Three methods on `RakPeerInterface` change signature:

```cpp
// Before
virtual void GetSystemList( DataStructures::List<SystemAddress>& addresses,
                            DataStructures::List<RakNetGUID>& guids ) const = 0;
virtual void GetSockets( DataStructures::List<RakNetSocket2*>& sockets ) = 0;
virtual void GetStatisticsList( DataStructures::List<SystemAddress>& addresses,
                                DataStructures::List<RakNetGUID>& guids,
                                DataStructures::List<RakNetStatistics>& statistics ) = 0;

// After
virtual void GetSystemList( std::vector<SystemAddress>& addresses,
                            std::vector<RakNetGUID>& guids ) const = 0;
virtual void GetSockets( std::vector<RakNetSocket2*>& sockets ) = 0;
virtual void GetStatisticsList( std::vector<SystemAddress>& addresses,
                                std::vector<RakNetGUID>& guids,
                                std::vector<RakNetStatistics>& statistics ) = 0;
```

The same substitution ran through the rest of the library — `TCPInterface`,
`ConsoleServer`, `LogCommandParser` and the plugin implementations all hold `std::vector`
or `std::deque` members now — but those are internal. The three above are the ones you call.

`PluginInterface2`'s own virtual callbacks are unaffected: none of them ever took a
`DataStructures::List`, and their signatures are unchanged in this fork. What does reach a
plugin is the namespace nesting in break 1 and the `std::string` substitution in break 3.

#### What to do

Change the variables you pass to `std::vector`. If you derive from `RakPeerInterface` or
override any of these three, update the overrides too — they are pure virtual, so a missed
one is a compile error and not a silent non-override. Elsewhere, `Size()` becomes `size()`,
`Push( x, _FILE_AND_LINE_ )` becomes `push_back( x )`, and `Insert( x, pos,
_FILE_AND_LINE_ )` becomes `insert( begin() + pos, x )` — the trailing `_FILE_AND_LINE_`
arguments every mutator took for the allocation tracker have no counterpart and are simply
dropped.

### 3. `RakString` and `RakWString` are gone

**Source break. The wire encodings are unchanged**, with one reader-side caveat noted at
the end of this section. `RakString.h` and `RakWString.h` no longer exist. Everywhere they
appeared, this fork uses `std::string`.

`RakString` was a reference-counted copy-on-write string with a pooled allocator, format
helpers, URL and path utilities and its own serialization. `std::string` replaces the
string; nothing replaces the utilities. `RakWString` has no replacement at all — nothing in
this fork serializes wide strings any more.

The wire encodings are unchanged. `RakString::Serialize` wrote a `uint16` length followed
by that many aligned bytes; `BitStream::Write( std::string )` writes exactly that.
`RakString::SerializeCompressed` called `StringCompressor::EncodeString`; so does
`BitStream::WriteCompressed( std::string )`. Anything that was on the wire as a `RakString`
is on the wire identically as a `std::string`.

Related signature changes:

```cpp
// StringCompressor - the RakString overloads are gone and every remaining one lost its
// trailing languageId parameter. The char* pair survives; the std::string pair is new.
void EncodeString( const char* input, int maxCharsToWrite, BitStream* output );
bool DecodeString( char* output, int maxCharsToWrite, BitStream* input );
void EncodeString( const std::string& input, int maxCharsToWrite, BitStream* output );
bool DecodeString( std::string& output, int maxCharsToWrite, BitStream* input );
```

The `RAKSTRING_TYPE` macro in `RakNetDefines.h`, which selected `RakString` or `RakWString`
depending on `_UNICODE`, is gone with them.

#### What to do

Replace `RakNet::RakString` with `std::string`. `C_String()` becomes `c_str()`,
`GetLength()` becomes `size()`. For the utility methods there is no drop-in: `RakString`'s
`URLEncode`, `MakeFilePath`, `FormatForPUTOrPost` and friends need replacing with whatever
your project already uses.

For `RakWString`: pick an encoding — UTF-8 is the obvious one — convert at your own
boundary, and put a `std::string` on the wire.

#### One behavioural difference to know about

`BitStream::Deserialize( std::string& )` calls `AlignReadToByteBoundary()` for a
zero-length string. `RakString::Deserialize` did not: it read the `uint16` length and, on
zero, returned without touching the read offset — while the *writer* had aligned
unconditionally, because `WriteAlignedBytes` aligns before it looks at the length. Stock
4.081 therefore could not round-trip an empty string written at a non-byte-aligned offset;
every field after it came back garbage. This fork fixes the reader.

The consequence for you: this fork's reader and a stock 4.081 reader disagree about an
empty string written at a non-aligned offset. The stock one is the one that is wrong, and
core RakNet never reaches the case because it never serializes strings, so this cannot
affect the connection handshake or the reliability layer. It can affect a plugin or an
application payload that writes an empty string after a bit-packed field.

### 4. `BitStream` and raw character buffers

**Source break, not a wire break.** `Write( std::string )` emits exactly what
`RakString::Serialize` emitted.

#### Before (stock 4.081)

```cpp
bs.Write( "hello" );        // five non-template overloads, char*/const char*/
bs.Write( charPtr );        // unsigned char*/const unsigned char*/const wchar_t*,
                            // each calling RakString::Serialize - length-prefixed
```

#### After

```cpp
bs.Write( std::string( s ) );    // same wire format as RakString::Serialize
bs.Write( s, lengthInBytes );    // for a raw byte range, which is a different thing
```

All the spellings deduction really produces — `char*`, `const char*`, `unsigned char*`,
`const unsigned char*`, and arrays of `char`/`unsigned char` of any extent, which is what
a string literal is — are now `= delete`d in the class declaration, so both calls above
are compile errors. The `wchar_t` spellings upstream also had go with them, and those
have no replacement: nothing in this fork serializes wide strings any more, so the caller
picks an encoding and writes a `std::string`.

The same treatment covers `WriteCompressed()`, `Read()` and `ReadCompressed()`. The rule is
one sentence: **a raw character buffer is never a valid argument to the one-argument form of
any of the four**, whatever its constness and whether it is narrow, wide or an array. Every
such call is a compile error naming a `std::string` alternative.

```cpp
bs.WriteCompressed( std::string( s ) );   // instead of WriteCompressed( charPtr )
bs.Read( str );                           // std::string&, instead of Read( charPtr )
bs.ReadCompressed( str );                 // likewise
bs.Read( output, numberOfBytes );         // still there, for a raw byte range
```

The deleted overloads carry an unused trailing tag parameter so that the alternative appears
in the compiler's diagnostic; C++17 has no `= delete( "reason" )`. The tag names the
direction — `Write_a_std_string_instead` on the write side, `Read_a_std_string_instead` on
the read side — so a rejected `Read` does not advise writing.

`Read( RakString& )` and `Read( RakWString& )` are gone with the types; `Read( std::string& )`
replaces them.

#### The entry points that forward

`WriteDelta()`, `Serialize()`, `WriteCompressedDelta()`, `SerializeCompressed()`,
`ReadDelta()` and `ReadCompressedDelta()` have no deletions of their own. They forward a raw
buffer into one of the four guarded functions, so they are compile errors through it —
`WriteDelta( charPtr, charPtr )` names the deleted `Write( char*, … )`. The only difference
is that the diagnostic is reported inside `BitStream.h` rather than at your call site.

#### Why deleting rather than restoring `Write( const char* )` with `std::string` semantics

Deleting forces every call site to be read. A caller who wrote `Write( p )` may have
meant the string at `p`, in which case `Write( std::string( p ) )` is right — or the
bytes at `p`, in which case the string form is wrong and `Write( p, length )` is the
replacement. A restored overload would silently pick one of those for them.

### 5. `ID_RPC_REMOTE_ERROR`'s payload is length-prefixed

**Wire-visible.** This is the one place this fork's bytes differ from stock 4.081 by
intent.

#### Before (stock 4.081)

The RPC4 plugin wrote the name of the unregistered function as a raw C string with its
terminator and no length prefix, from all three sites that produce the error — the two
in `RPC4::OnReceive` and the loopback one in `RPC4::CallLoopback`:

```cpp
bsOut.Write( functionName.C_String(), functionName.GetLength() + 1 );  // network
strcpy( (char*)p->data + 2, uniqueID );                                // loopback
```

Its only reader, the receive loop in `RPC4::CallBlocking`, read it back as a
length-prefixed `RakString`:

```cpp
bsIn.IgnoreBytes( 2 );
bsIn.Read( functionName );   // uint16 length, then that many bytes
```

So upstream could not parse its own error packet: the reader took the first two
characters of the function name as the length and then ran off the end. There was no
working behaviour here to be compatible with.

#### After

All three sites write the length-prefixed form, `BitStream::Write( std::string )` — a
`uint16` length followed by the characters, no terminator — which is what the reader
already expected. The reader is unchanged.

#### What to do about it

It is confined to the RPC4 plugin's payload; the core protocol is untouched. A peer running
stock 4.081 and a peer running this fork will disagree on the contents of an
`ID_RPC_REMOTE_ERROR` packet — but since neither stock peer could parse the stock form,
what is lost is a message that never worked. Code that reached into `packet->data + 2`
and treated it as a C string must read it with `BitStream::Read( std::string )` instead.
`ID_RPC4_CALL` is unaffected: it used `StringCompressor` before and after.

### 6. `Connect` and `ConnectWithSocket` lost their `PublicKey*`

**Source break, not a wire break.** RakNet has no transport security
([ADR-0010](docs/adr/0010-raknet-has-no-transport-security.md)), so the parameter that
carried a server's public key is gone, and every argument after it moves up one slot.

#### Before (stock 4.081)

```cpp
peer->Connect( host, port, password, passwordLength, 0, socketIndex, 12, 500, 0 );
peer->ConnectWithSocket( host, port, password, passwordLength, socket, 0, 12, 500, 0 );
```

#### After

```cpp
peer->Connect( host, port, password, passwordLength, socketIndex, 12, 500, 0 );
peer->ConnectWithSocket( host, port, password, passwordLength, socket, 12, 500, 0 );
```

#### What to do

Delete the key argument. A call that passed only the first four arguments, or five with
`ConnectWithSocket`, needs no change.

Left alone, an old call would compile and shift every later argument by one slot: its
`0` key would become the socket index, its socket index the attempt count, and so on.
It doesn't, because `RakPeerInterface` declares deleted overloads that take an `int` in
the key's old slot. An old call with `0` there picks a deleted overload, and one with
`nullptr` or a `PublicKey` matches nothing, so either fails to compile. They reach
through a `RakPeer` too.

The same overloads catch a new-order call that passes an `int` literal in that slot, such
as `Connect( host, port, 0, 0, 0, 12, 500 )`. Write that argument unsigned (`0u`), or
leave it out if it is the default.

### 7. `StatisticsToString` returns a `std::string`

**Source break, not a wire break.** The report's text is byte-for-byte what stock wrote.

#### Before (stock 4.081)

```cpp
char buffer[2048];
StatisticsToString( peer->GetStatistics( address ), buffer, 2 );
```

The function wrote into `buffer` without knowing its size. How large the buffer had to be
was stated nowhere, so the only way to size it was to read the implementation. A null
statistics pointer wrote `"stats is a NULL pointer in statsToString\n"` in place of a
report.

#### After

```cpp
RakNetStatistics* statistics = peer->GetStatistics( address );
if( statistics != nullptr )
{
    const std::string report = StatisticsToString( *statistics, 2 );
}
```

The function takes a `const RakNetStatistics&` and returns the whole report. The `char*`
form is gone, with no overload left to keep old calls compiling.

#### What to do

Drop the buffer and take the return value. **Check the result of `GetStatistics` before
dereferencing it.** It returns null when the system isn't connected, when the Peer is shut
down, or when the network thread doesn't answer within `BLOCKING_QUERY_TIMEOUT_MS`, and a
reference can't carry that case the way the old pointer did.

Verbosity 0 is low, 1 is medium, and 2 or more is high. Stock's header also documented a
level 3 for "debugging congestion control". There never was one: 3 has always printed the
same report as 2.

## Also removed

These features are simply not here. Code that used one stops compiling, unless its entry
says otherwise. Where an entry names no replacement, this fork is not a drop-in for it, and
you will need to keep the stock implementation or do without.

**Plugins:** `ReplicaManager3`, `FullyConnectedMesh2`, `ConnectionGraph2`, `ReadyEvent`,
`TeamBalancer`, `TeamManager`, `FileListTransfer`, `DirectoryDeltaTransfer`,
`CloudClient`/`CloudServer`, `HTTPConnection`/`HTTPConnection2`, `EmailSender`, `DynDNS`,
`Rackspace`, the Autopatcher, `NetworkIDManager`/`NetworkIDObject`, `StringTable`,
`TableSerializer`, `VariableDeltaSerializer`, and `DataCompressor`.

**Data structures:** `DS_List`, `DS_Map`, `DS_Queue`, `DS_LinkedList`,
`DS_QueueLinkedList`, `DS_BPlusTree`, `DS_BinarySearchTree`, `DS_Heap`, `DS_Hash`,
`DS_Multilist`, `DS_OrderedChannelHeap`, `DS_Table`, `DS_Tree`, `DS_WeightedGraph`,
`DS_BytePool`. The standard library covers all of them.

**Utilities:** `RakString`, `RakWString`, `RakNetSmartPtr`, `RefCountedObj`, `SimpleMutex`,
`RakSleep`, `LocklessTypes`, `Base64Encoder`, `CheckSum`, `FormatString`, `Itoa`,
`EpochTimeToString`, `GridSectorizer`, `ThreadPool`, `Rand.h` (`RakNetRandom` and the
`seedMT`/`randomMT`/`frandomMT`/`fillBufferMT` functions), and the
`Gets`/`Getche`/`Kbhit`/`_FindFirst` platform shims. `<mutex>`, `<thread>`, `<atomic>` and
`<chrono>` replace the threading and timing ones, and `<random>` replaces `Rand.h`.
`SuperFastHash`, `SuperFastHashFile` and `SuperFastHashFilePtr` are gone from
`SuperFastHash.h`; `SuperFastHashIncremental` stays.

**`SingleProducerConsumer.h`.** Gone, with no replacement. Use a `std::mutex` and a
`std::deque`. `ThreadsafePacketLogger`, its only user, now keeps its lines in private
members, so `ThreadsafePacketLogger::logMessages` is no longer visible to subclasses.

**`DS_ByteQueue.h`.** Gone. `TCPInterface` and `PacketizedTCP`, its only users, now buffer
through `TCPByteBuffer` (`TCPByteBuffer.h`), so `RemoteClient::outgoingData` and
`PacketizedTCP::Connection::bytes` have that type. Code that reached them through a subclass
calls `Append`, `Size`, `Peek`, `Read`, `Consume` and `Contiguous` instead of `WriteBytes`,
`GetBytesWritten`, `ReadBytes`, `IncrementReadOffset` and `PeekContiguousBytes`. `Peek` and
`Read` copy all the bytes asked for or none, where `ReadBytes` read what there was.
`DecrementReadOffset` and `Print` have no counterpart.

**`DS_RangeList.h`.** Gone. `ReliabilityLayer`, its only user, now keeps acknowledged and
missing datagram numbers in `RakNet::SequenceRanges` (`SequenceRanges.h`), which writes and
reads the same bytes. Code that walked `RangeList::ranges` and its `minIndex` and `maxIndex`
walks `Ranges()` and each run's `first` and `last` instead.

**`DS_OrderedList.h`.** Gone. Each user now holds a standard container, so the protected
and `\internal` members below changed type. Code that reached them through a subclass uses
the standard interface (`find`, `emplace`, `erase`, iteration) instead of
`GetIndexFromKey`, `Insert`, `RemoveAtIndex` and `operator[]`.

| Member | Now |
|--------|-----|
| `CommandParserInterface::commandList` | `std::map<std::string_view, RegisteredCommand, CommandNameLess>`, ordered ignoring ASCII case |
| `MessageFilter::filterList` | `std::map<int, FilterSet*>` |
| `FilterSet::allowedRPC4` | `std::set<std::string>` |
| `NatPunchthroughServer::users` | `std::map<RakNetGUID, User*>` |
| `RPC4::localCallbacks` | `std::map<MessageID, LocalCallback*>` |
| `RPC4::LocalCallback::functions` | `std::set<std::string>` |
| `RPC4::LocalSlot::slotObjects` | `std::set<LocalSlotObject>` |
| `StatisticsHistory::objects` | `std::vector<TrackedObject*>`, sorted by `objectId` |
| `UDPProxyCoordinator::forwardingRequestList` | `std::map<SenderAndTargetAddress, ForwardingRequest*>` |
| `UDPProxyServer::loggingInCoordinators`, `loggedInCoordinators` | `std::set<SystemAddress>` |

The comparison functions they were declared with are gone too: `RegisteredCommandComp`,
`FilterSetComp`, `MessageFilterStrComp` and `SplitPacketChannelComp`, and the static members
`NatPunchthroughServer::NatPunchthroughUserComp`, `RPC4::LocalCallbackComp`,
`RPC4::LocalSlotObjectComp`, `StatisticsHistory::TrackedObjectComp`,
`UDPProxyCoordinator::ServerWithPingComp` and `UDPProxyCoordinator::ForwardingRequestComp`.
`LocalSlotObject` and `SenderAndTargetAddress` have an `operator<` in their place.

**`DS_ThreadsafeAllocatingQueue.h`, `DS_MemoryPool.h`.** Gone. The queues that
`RakPeer`, `TCPInterface` and `UDPForwarder` hand work between threads with are now
`RakNet::ThreadsafeQueue` (`ThreadsafeQueue.h`), which holds each item by value, so
`Push` takes the item itself and `Pop` returns a `std::optional`. Nothing is allocated from
the queue first, and there is no `Allocate`, `Deallocate` or `SetPageSize`.
`TCPInterface::incomingMessages` holds `std::unique_ptr<Packet>`, and the unused
`requestedCloseConnections` and `newRemoteClients` are gone. `MemoryPool` had no other
user left, and `_DISABLE_MEMORY_POOL` is no longer read.

**`SocketLayer`:** `GetSubNetForSocketAndIp`, `GetMyIP`, `GetFirstBindableIP` and
`GetSystemAddress_Old`. Use `RakNetSocket2::GetMyIP` in place of `GetMyIP`. Use
`GetSystemAddress` in place of `GetSystemAddress_Old`.

**Console platform headers:** `PS3Includes.h`, `PS4Includes.h`, `VitaIncludes.h`,
`XBox360Includes.h`.

**`LinuxStrings.h`.** Gone. On Linux it gave the MSVC names `_stricmp`, `_strnicmp` and
`_vsnprintf`; code that called them through it calls `strcasecmp`, `strncasecmp` or
`vsnprintf`. Where RakNet used them, command names, the host `localhost` and the bind host
`UNASSIGNED_SYSTEM_ADDRESS` now match ignoring ASCII case only, whatever the locale.

**Bindings:** the SWIG C# bindings (`Swig/`) are gone. They were never regenerated against
this fork's API and would not have compiled against it. If you need C#, generate your own
bindings against the DLL. Stock 4.081's `Swig/` is the place to start.

**Security:** `LIBCAT_SECURITY` and `SecureHandshake.h`, which never compiled in this
fork; `InitializeSecurity`, `DisableSecurity`, `AddToSecurityExceptionList`,
`RemoveFromSecurityExceptionList`, `IsInSecurityExceptionList` and
`GetClientPublicKeyFromSystemAddress`; `PublicKey`, `PublicKeyMode` and
`SECURITY_INITIALIZATION_FAILED`. RakNet has no transport security, so provide it outside
RakNet, for example with DTLS or an encrypted tunnel
([ADR-0010](docs/adr/0010-raknet-has-no-transport-security.md)). A build that still defines
`LIBCAT_SECURITY` to 1 stops with an `#error`. The wire is unchanged: this fork writes and
reads the handshake's security fields as an insecure stock Peer does, and
`ID_REMOTE_SYSTEM_REQUIRES_PUBLIC_KEY`, `ID_OUR_SYSTEM_REQUIRES_SECURITY` and
`ID_PUBLIC_KEY_MISMATCH` keep their values. `TwoWayAuthentication` hashes with SHA1, as
every buildable configuration already did.

**Build switches:** `PREALLOCATE_LARGE_MESSAGES` and `USE_THREADED_SEND`. Neither
compiles in 4.081, so nothing you were doing stops working.

- `PREALLOCATE_LARGE_MESSAGES` selected a different strategy for reassembling split packets.
  Its code never compiled in any RakNet release.
- `USE_THREADED_SEND` sent outgoing datagrams from a worker thread, and `SendToThread.h` went
  with it. Its code stopped compiling when stock moved sends onto `RakNetSocket2`. A build
  that still defines it now compiles and sends inline from the update cycle.

**Congestion control:** `USE_SLIDING_WINDOW_CONGESTION_CONTROL` and `CCRakNetUDT` (with
`CCRakNetUDT.h`). Sliding window is the only algorithm. Stock defaulted the switch to 1, so
the wire format is unchanged for anyone on the default. The switch is no longer read: a
build that sets it to 0 compiles and uses sliding window, and so cannot talk to a stock Peer
built with 0, whose datagram headers carry a timestamp.

**Configuration macros:** `RPC4_GLOBAL_REGISTRATION_MAX_FUNCTIONS` and
`RPC4_GLOBAL_REGISTRATION_MAX_FUNCTION_NAME_LENGTH`. Unlike most entries here, a build that
still defines them compiles; they are no longer read. `RPC4GlobalRegistration` has no cap on
the number of global registrations or on the length of a name.

**`_USE_RAK_MEMORY_OVERRIDE`.** Source-only. Replace the global `operator new`/`delete`
instead. A build that still defines it compiles, and the `OP_NEW` templates are plain
`new`/`delete` either way.

**`RakAlloca.h`, `USE_ALLOCA`, `MAX_ALLOCA_STACK_ALLOCATION`.** Source-only, not
wire-visible. `RakAlloca.h` is gone, and RakNet no longer uses `alloca` anywhere. The public
`RakMemoryOverride.h` used to include it, which pulled `<malloc.h>` (and `<alloca.h>` outside
Windows and FreeBSD) into every file that included a RakNet header. Code that called
`alloca`, `_alloca` or `malloc.h` functions without including the header itself will now fail
to compile. Fix: include `<malloc.h>`/`<alloca.h>` directly.

`USE_ALLOCA` and `MAX_ALLOCA_STACK_ALLOCATION` are no longer read. A build that defines
them still compiles, and it loses nothing: the stack buffers they controlled have been
replaced by code that needs no scratch buffer at all.

**`PRINTF_64_BIT_MODIFIER`.** Source-only. The `RakNetTypes.h` macro that expanded to
`"I64"` on MSVC and `"ll"` elsewhere is gone, because every supported compiler accepts the
standard specifiers. Replace `"%" PRINTF_64_BIT_MODIFIER "u"` with `"%" PRIu64` (and `d` with
`PRId64`) from `<cinttypes>`, and pass the `uint64_t`/`int64_t` value without a cast.

**`BITS_TO_BYTES`, `BYTES_TO_BITS`.** Source-only. The `RakNetTypes.h` macros are gone. Use
`RakNet::BitsToBytes` and `RakNet::BytesToBits`, which are `constexpr` functions that take
and return `BitSize_t` (`uint32_t`). The macros computed in the argument's type, so a call
on an `int` now converts it to `uint32_t` and returns `uint32_t`.

**`NonNumericHostString`.** The `RakNetTypes.h` function that guessed from a string's
letters whether it was a host name is gone. Check the return value of
`SystemAddress::FromString` instead. See [Numbers in strings are read
whole](#numbers-in-strings-are-read-whole) for how a host is now classified.

`INTERNAL_PACKET_PAGE_SIZE` is no longer read. It sized the memory pool `ReliabilityLayer`
kept its per-message objects in, and those are now made with `new`. A build that defines
it still compiles.

The plugins that remain are `NatPunchthroughClient`/`Server`, `NatTypeDetectionClient`/
`Server`, `Router2`, `RelayPlugin`, `UDPProxyClient`/`Coordinator`/`Server`,
`UDPForwarder`, `RPC4`, `MessageFilter`, `TwoWayAuthentication`, `StatisticsHistoryPlugin`,
`RakNetTransport2`, `TelnetTransport`, and the `PacketLogger` family.

## `RakAssert` follows `NDEBUG`

Stock defined `RakAssert( x )` as `assert( x );` under `_DEBUG` and as nothing otherwise.
MSVC's Debug configuration defines `_DEBUG`, but a CMake Debug build with GCC or Clang
defines neither `_DEBUG` nor `NDEBUG`, so there `RakAssert` was off while every `assert`
was on. Now the default is `assert( x )` with no condition, so it is on exactly when
`assert` is. Three things follow:

- **GCC and Clang Debug builds assert where they did not before.** A call that broke a
  `RakAssert` precondition, such as `Send` with an out-of-range priority, ran on there and
  now stops. MSVC builds behave as before, as does any build that defines `NDEBUG`.
- **You can still override it.** `RakNetDefines.h` defines `RakAssert` only if it isn't
  defined yet, after including `RakNetDefinesOverrides.h`. Define it there to route it to
  your own handler, or to nothing to turn it off.
- **A `RakAssert` of your own needs its semicolon.** Stock's macro supplied one, so
  `RakAssert( x )` without a `;` compiled in a `_DEBUG` build. Now it doesn't; add the `;`.

## Fixed numeric constants are `RakNet::` constants

These were macros, all but `MINIMUM_NEGOTIATED_MTU_SIZE` already in stock. They are now
`inline constexpr` variables in `namespace RakNet`, with the same names and values:

| Constant | Header | Type |
|----------|--------|------|
| `MINIMUM_NEGOTIATED_MTU_SIZE` | `MTUSize.h` | `int` |
| `UDP_HEADER_SIZE` | `MTUSize.h` | `int` |
| `CC_TIME_TYPE_BYTES` | `CCRakNetSlidingWindow.h` | `size_t` |
| `NUMBER_OF_ORDERED_STREAMS` | `ReliabilityLayer.h` | `unsigned char` |
| `RESEND_TREE_ORDER` | `ReliabilityLayer.h` | `int` |
| `REMOTE_MAX_TEXT_INPUT` | `TransportInterface.h` | `int` |
| `SHA1_LENGTH` | `DR_SHA1.h` | `unsigned int` |
| `MESSAGE_FILTER_MAX_MESSAGE_ID` | `Plugins/MessageFilter.h` | `unsigned short` |
| `NONCE_TIMEOUT_MS` | `Plugins/TwoWayAuthentication.h` | `RakNet::Time` |
| `TWO_WAY_AUTHENTICATION_NONCE_LENGTH` | `Plugins/TwoWayAuthentication.h` | `unsigned int` |
| `HASHED_NONCE_AND_PW_LENGTH` | `Plugins/TwoWayAuthentication.h` | `unsigned int` |
| `UDP_FORWARDER_MAXIMUM_TIMEOUT` | `Plugins/UDPProxyCommon.h` | `RakNet::TimeMS` |
| `SH_TYPE_MAX` | `Plugins/StatisticsHistory.h` | `SHValueType` |

`CHALLENGE_MINIMUM_TIMEOUT` is gone from `TwoWayAuthentication.h`; only the plugin's own
source uses it. `CommandParserInterface::VARIABLE_NUMBER_OF_PARAMETERS` is now
`static constexpr`, so it works in a constant expression.

The settings you can override stay macros: everything in `RakNetDefines.h`, and
`MAXIMUM_MTU_SIZE` and `MINIMUM_MTU_SIZE` in `MTUSize.h`. So do the version macros in
`RakNetVersion.h`.

#### What to do

- **Code outside `namespace RakNet`** writes `RakNet::UDP_HEADER_SIZE`, or adds a `using`
  for it, as for any other RakNet name.
- **A preprocessor test of one of them**, such as `#if NUMBER_OF_ORDERED_STREAMS > 16` or
  `#ifdef SHA1_LENGTH`, no longer works. `#ifdef` is now false, and `#if` treats the name as
  0. Use `if constexpr` or `static_assert` instead.
- **A macro of your own with one of these names** now breaks the build at the declaration.
  Rename it.

## Exceptions and out-of-memory

No signature changed here, but where you hook out-of-memory did. RakNet is
*exception-neutral* ([ADR-0004](docs/adr/0004-raknet-is-exception-neutral.md)): it builds
with exceptions disabled, never throws or catches, and fails the same way whether your build
has exceptions or not. Recoverable failures come back as return values. Allocation failure
and mutex lock failure (`std::mutex`, `std::shared_mutex`) are fatal, and RakNet promises
nothing after one.

Catching an exception thrown through RakNet is unsupported, including in the mixed build
where RakNet is compiled without exceptions and your application with them: the catch works
but skips RakNet's destructors, so its locks stay held. To log before the process dies,
install `std::set_new_handler`. The runtime calls it before throwing in both modes; on MSVC
a fail-fast skips `std::set_terminate`, so that is not a reliable hook.

To control RakNet's memory, replace the global `operator new`/`delete`. `SetMalloc` and
friends redirect only the `rakMalloc` family. In stock 4.081, `SetNotifyOutOfMemory` fired
wherever a `rakMalloc`-family call returned null and was checked, and those checks covered
every `RakString` and `RakWString` buffer. With `_USE_RAK_MEMORY_OVERRIDE` at 1, `SetMalloc`
also reached the `DataStructures` containers. Here those are `std::string` and standard
containers, which fail through `std::bad_alloc` and which neither hook reaches, so
`SetNotifyOutOfMemory` is left with packet and buffer allocations in the core. If you relied
on it as your OOM hook, move that code into a new handler.

For a `Packet`, `SetNotifyOutOfMemory` now fires only when its payload can't be allocated.
Stock took the `Packet` struct itself from a memory pool, and a pool that could not grow
also fired it, and `AllocatePacket` returned null. Here the struct is made with `new`, so
failing to make it is fatal like any other allocation. `AllocatePacket` still returns null
when the payload allocation fails.

## Limits that stock did not have

These reject inputs that stock 4.081 accepted. They break no build, except where an entry
below adds a pure virtual function or changes a member a subclass can see.

The first two concern an integration that moves very large messages. They are the *same*
limit seen from its two ends, and they are derived from one another rather than chosen
separately.

**A Peer will not reassemble a message split into more than 65536 chunks.** Stock read
`splitPacketCount` off the wire with no upper bound and immediately allocated a pointer
array of that size, so a single 14-byte message could ask for 16 GiB and a single datagram
carrying 105 of them could ask for over a terabyte. 65536 is the keyspace of the 16-bit
split-packet id, which already bounded the number of simultaneously live channels, so both
split-packet limits now come from the same wire field. A datagram claiming more is dropped.
Stalled channels are also reaped on the connection's timeout rather than held until reset.
A chunk other than the last that is not a whole number of bytes is dropped too, where stock
wrote past the end of the reassembled message. No conforming sender produces one.

`MAXIMUM_SPLIT_PACKET_COUNT`, `Source/ReliabilityLayer.h`.

**A Peer will not send a message larger than 33,816,576 bytes.** `Send`, `Send( BitStream* )`
and `SendList` return 0 — their documented "bad input" answer — for anything larger, where
stock computed `length * 8` in `int` and had undefined behaviour from 268435456 bytes up.
`SendList` applies the limit to the concatenation of its blocks, since that is the message
the far end reassembles. Loopback sends are held to the same limit.

`MAXIMUM_MESSAGE_SIZE`, `Source/MTUSize.h`.

The value is the receive-side cap times the payload one datagram carries at 576, the lowest
MTU the handshake can settle on: `65536 x ( 576 - 28 - 9 - 23 )`. Deriving it at the *floor*
rather than at the MTU actually negotiated is what makes the two ends agree by construction —
a message this Peer will emit is one every Peer will accept, whichever MTU the two ends land
on and whichever target a broadcast reaches. A connection at MTU 1492 could physically carry
93.8 MiB, but sizing the limit to that would mean `Send` succeeding or failing on the outcome
of a handshake the caller never saw.

Neither limit is configurable, and neither is reachable by a conforming stock 4.081 sender in
practice: a real sender's chunk count is bounded by its own message size and MTU. If your
application does move messages above 33.8 MiB, it has to chunk them itself — which it was
already doing implicitly, and now finds out synchronously instead of by having the far end
drop every piece.

**`PacketizedTCP::SendList` takes at most 512 parts.** With more it returns false and sends
nothing. Stock wrote the 512th part one entry past its stack arrays, and with more it sent
whatever lay past them as well. If your application passes more, join some of them first, or
call `Send` with the whole message.

### What a System can make a Peer hold while Messages are incomplete

Stock held, for as long as a connection lived, whatever a System sent that could not yet be
delivered: chunks of split messages still being reassembled, and ordered or sequenced
messages waiting behind a missing one. Nothing bounded either. One System could open split
messages under every one of the 65,536 split-packet ids, or send ordered messages past a gap
it never filled, until the Peer ran out of memory. A System still in the middle of the
connection handshake could do the same.

Now:

- **A System that has not finished the handshake may send only its connection request.**
  Split chunks and ordered or sequenced messages from it are dropped before they are held.
  Stock's own connection request is one unsplit reliable message, so a stock 4.081 peer
  connects as before.
- **Each connection may make the Peer hold at most `RELIABILITY_LAYER_CONNECTION_BYTE_BUDGET`
  bytes**, twice `MAXIMUM_MESSAGE_SIZE` by default: enough to reassemble one largest message
  with room beside it. Past it, unreliable data is dropped and counted, and the connection
  stays open. Reliable or ordered data closes the connection instead, since it was already
  acknowledged and dropping it would lose it silently.
- **All connections together may make the Peer hold at most
  `RELIABILITY_LAYER_PEER_BYTE_BUDGET` bytes**, eight times `MAXIMUM_MESSAGE_SIZE` by default.
  Past it, the connection holding the most is closed.

A connection closed at a budget is reported to your application as `ID_CONNECTION_LOST`,
exactly as a timed-out one is, and plugins see `LCR_CONNECTION_LOST`. The far end is sent
`ID_DISCONNECTION_NOTIFICATION`. No new message id or reason was added.

Both budgets are `#ifndef` macros in `Source/RakNetDefines.h`; override them in
`RakNetDefinesOverrides.h` like any other. Lower them for many connections on constrained
hardware. Raise them if your application exchanges several near-maximum messages at once over
one connection, or across many.

**`RakNetStatistics` has four new fields**, appended after `packetlossTotal`, which changes the
struct's size and layout. Code that copies it field by field or reads it by name is
unaffected. Rebuild anything that shares the struct across a binary boundary.

| Field | Meaning |
|---|---|
| `bytesHeldForReassemblyAndOrdering` | What this connection holds against its budget now |
| `messagesDroppedOverConnectionBudget` | Unreliable data dropped at this connection's budget |
| `connectionsClosedOverConnectionBudget` | Connections closed at their own budget, over the Peer's lifetime |
| `connectionsClosedOverPeerBudget` | Connections closed at the Peer-wide budget, over the Peer's lifetime |

The last two are Peer-wide totals, the same in every connection's statistics, since a closed
connection has no statistics left to read. If a legitimate System trips a budget, these say
which one.

### What unconnected senders can make a Peer queue

Stock queued, with no limit, every datagram its receive thread read until the update thread
got to it, and every unconnected ping, pong, out-of-band message and advertisement until the
application called `Receive`. A sender that never connected could grow either queue while the
update thread was busy or the application was not draining.

Now:

- **At most `MAX_BUFFERED_RECEIVED_DATAGRAMS` datagrams (8192) wait for the update thread.**
  Past that the newest is dropped, as a full socket buffer would drop it, and the reliability
  layer recovers the same way.
- **At most `MAX_PENDING_OFFLINE_MESSAGES` Packets from unconnected Systems (1024) wait for
  `Receive`.** Past that a new unconnected ping, pong, out-of-band message or advertisement is
  dropped whole; a dropped ping is not answered. Messages from connected Systems are neither
  counted nor capped, since they were acknowledged on arrival: draining `Receive` every tick
  remains your application's job, and `Receive`'s header now says so.

Both are `#ifndef` macros in `Source/RakNetDefines.h`. `RakPeerInterface` gains two getters
that count the drops over the Peer's lifetime, `GetReceivedDatagramsDroppedAtCap` and
`GetOfflineMessagesDroppedAtCap`. They are pure virtual, so a class of your own that
implements `RakPeerInterface` has to add them.

A datagram your `SetIncomingDatagramEventHandler` callback rejects is now given back to the
receive pool. Stock leaked it, one buffer per rejected datagram; the callback's contract
already said the struct was valid only for the call, so nothing that honoured it changes.

### What a TCP client can make `TCPInterface` and `PacketizedTCP` hold

Stock read every TCP client as fast as it sent, into a queue only `Receive` drains; buffered
every `Send` to a client that never read; and let a `PacketizedTCP` client announce a message
of up to 4 GiB and buffer toward it. Any client, before the application had said a word to
it, could grow any of these without limit.

Now, each set at runtime on the interface:

- **`SetMaxIncomingBytesPerClient`, default 1 MiB.** At the cap the receive thread stops
  reading that client's socket until `Receive` drains it, so TCP flow control slows the
  sender. Nothing is dropped and nothing is closed; a client your application polls slowly
  just sends slowly. Counted by `GetIncomingBytesCapStallCount`.
- **`SetMaxOutgoingBytesPerClient`, default 2 × `MAXIMUM_MESSAGE_SIZE`.** A `Send` that would
  take a client's unsent bytes past the cap closes the connection instead, reported by
  `HasLostConnection`: the far end is not reading. A single `Send` larger than the cap does
  too. `GetOutgoingDataBufferSize` still tells you how close a client is. Counted by
  `GetOutgoingBytesCapCloseCount`.
- **`PacketizedTCP::SetMaxMessageLength`, default `MAXIMUM_MESSAGE_SIZE`.** A header
  announcing more closes the connection, reported by `HasLostConnection`, since a TCP stream
  cannot be re-framed after skipping a frame. Plugins see it as `LCR_CONNECTION_LOST`.
  Counted by `GetMessageLengthCapCloseCount`.

`PacketizedTCP` also stops losing a client that reconnects from the address it last
connected from before your application saw the old connection's loss. Stock leaked a buffer
and then dropped everything the reconnect sent. Each `Receive` and `Has...` call now takes
every pending connection event from `TCPInterface` rather than one of each, so data from a
connection whose new event was still queued is no longer dropped either.

A subclass of `PacketizedTCP` sees its protected `connections` map hold a `Connection`
rather than a `ByteQueue`, and `AddToConnectionList` and `RemoveFromConnectionList` are
replaced by `CountConnection`. `RemoteClient::SendOrBuffer` takes the cap and returns
whether it hit it.

### What a System can make a plugin hold

Several plugins kept, per remote message, an entry nothing bounded. Now each is capped by a
runtime setter with a counter getter, and prints once per plugin the first time the cap
bites:

- **`RelayPlugin::SetMaxNameLength`, default 256 bytes.** An add request with a longer name
  is answered `RPE_ADD_CLIENT_NOT_ALLOWED`, and a join request with a longer group name
  `RPE_JOIN_GROUP_FAILURE`. Counted by `GetNamesRefused`. A repeated add request from a
  participant now takes it out of its group first, so the group's other members see
  `RPE_USER_LEFT_ROOM`. Stock left its old copy in the group, which then never emptied: an
  add, join, add, join loop leaked a group per cycle, past the System's disconnect.
- **`UDPProxyCoordinator::SetMaxForwardingRequestsPerSystem`, default 8**, and
  **`SetMaxServerSelectionBitstreamBytes`, default 1024.** A forwarding request past either
  is answered `ID_UDP_PROXY_ALL_SERVERS_BUSY`. A request counts from when it arrives until it
  is answered, and after a success for its own `timeoutOnNoDataMS`. Counted by
  `GetForwardingRequestsRefused` and `GetServerSelectionBitstreamsRefused`.
- **`UDPProxyClient::SetMaxServersPerPingGroup`, default 64.** Servers past the cap are not
  pinged; counted by `GetPingServersTruncated`. A coordinator now has at most one group of
  pings in flight: a new request to ping replaces the live one, which first reports what it
  has, as a timeout would. Counted by `GetPingServerGroupsReplaced`. A request listing no
  server, or cut short, makes no group or only what it lists, and groups go with the
  coordinator's connection.
- **`TwoWayAuthentication::SetMaxNoncesPerSystem`, default 4.** A nonce request past the cap
  evicts that System's oldest nonce, so a System that retries is never locked out. Counted by
  `GetNoncesEvicted`. `Update` now frees every nonce older than `NONCE_TIMEOUT_MS` (10 s);
  stock freed at most one per call, after 5 s, so a flood outgrew it.
- **`NatTypeDetectionServer` and `NatTypeDetectionClient`** queue at most
  `MAX_BUFFERED_RECEIVED_DATAGRAMS` datagrams from their own sockets, the core's macro, and
  drop the newest past it. Counted by `GetReceivedDatagramsDroppedAtCap`.

`StatisticsHistoryPlugin::SetTrackConnections` now documents that tracking new connections
without removing lost ones grows the statistics on every reconnect.

Each plugin gained protected or `\internal` members, so a subclass or a binary that shares
the class layout has to be rebuilt.

## Plugins that act only on Solicited or Designated messages

Stock plugins believed any connected System that claimed to have set something up for
them. This fork acts on such a claim only if it answers a request the Peer made itself
(*Solicited*), or comes from a System the application named for that role (*Designated*).
Nothing is designated by default, and an undesignated System's claim is consumed and
dropped. No signature changed, so nothing here stops a build. The reasoning is
[ADR-0006](docs/adr/0006-entitlement-comes-from-solicitation-or-designation.md).

**`Router2`.** Stock moved a connection to `<sender's IP>:<any port>` for any connected
System that sent `ID_ROUTER_2_FORWARDING_ESTABLISHED` or `ID_ROUTER_2_REROUTED` naming
it. Any System could put itself in the middle of any other connection.

- As the source, a Peer now takes `ID_ROUTER_2_FORWARDING_ESTABLISHED` only from the
  router it asked, while that request is outstanding. Nothing to do.
- As the endpoint, a Peer takes `ID_ROUTER_2_REROUTED` only from a router designated with
  `Router2::AddIntermediary( SystemAddress )`, and moves a live connection only if it is
  already forwarded. A direct connection is never moved. A designation lapses when the
  router's connection closes, and must be made again if it reconnects.

New forwarded connections work without any designation, since the endpoint has nothing to
move until the source connects. What needs it is the endpoint surviving the loss of its
router: if your endpoints must stay connected when the source re-routes through another
System, call `AddIntermediary` on the endpoint for **every** System that may route to it,
including the first. An undesignated router's `ID_ROUTER_2_REROUTED` no longer reaches
`Receive`.

A Designated router may announce at most 16 forwarded connections that have not yet
connected. `Router2::SetMaxPendingForwardsPerIntermediary` changes the cap, and
`GetPendingForwardsRefused` counts what it dropped.

**`UDPProxyClient`.** Stock took every `ID_UDP_PROXY_GENERAL` message from any connected
System. A request to ping the proxy servers made the Peer ping every address it listed, a
forwarding notification made it ping an address of the sender's choosing and fire
`OnForwardingNotification`, and any System could fire any of the requester's result
callbacks with a proxy address of its choosing.

- As the requester, a Peer now takes a result only from the coordinator it asked, for a
  target it asked about, while that request is outstanding. A final result retires the
  request; so do `timeoutOnNoDataMS` and the coordinator's connection closing.
  At most `UDPProxyClient::MAX_OUTSTANDING_REQUESTS` (64) may be outstanding, and
  `RequestForwarding` returns `false` at the cap. A result later than `timeoutOnNoDataMS`
  fires no callback, so pass comfortably more than the coordinator's three-second ping wait.
- As the target, a Peer takes a forwarding notification only from a coordinator designated
  with `UDPProxyClient::AddCoordinator( SystemAddress )`. The same goes for the request to
  ping the proxy servers, which both ends receive. A designation lapses when the
  coordinator's connection closes, and must be made again if it reconnects.

**Call `AddCoordinator` on every Peer that may be a forwarding target.** Without it the
target never pings the proxy server, so a target behind NAT never opens its router to it and
is unreachable, and `OnForwardingNotification` never fires. The requester's own results need
no designation. An undesignated requester ignores the ping request, and the coordinator
goes on without its pings after its three-second ping timeout.

**`UDPProxyCoordinator`.** Stock forwarded from whatever source address a forwarding
request named, so any connected System could have a proxy server forward from an address
that was not its own. It also filed a ping reply under the `(source, target)` pair the reply
named, taking any sender other than the source as the target, so any connected System could
choose which proxy server another pair was given.

- The source is now always the requester, at its address as the coordinator sees it. The
  `sourceAddress` argument of `UDPProxyClient::RequestForwarding` is still sent and ignored,
  and every result names the requester's address as its source. Nothing to do, unless you
  requested forwarding *on behalf of* another System: that System now has to request it
  itself. A target named by address still need not be connected to the coordinator.
- A ping reply counts only from one of the pair's own ends, the two Systems the coordinator
  asked. Anything else is dropped. Nothing to do.
- Proxy servers whose summed pings are equal are all tried, in the order they logged in.
  Stock kept only the first of them, so with two unresponsive servers it tried one and
  reported `ID_UDP_PROXY_ALL_SERVERS_BUSY` when that one failed. Nothing to do.

**`UDPProxyServer`.** Stock opened forwarding for a forwarding request from any connected
System, and sent it the port, because its check that the sender was a coordinator it had
logged in to always passed. Any System could have a proxy server forward between two
addresses of its choosing. A proxy server now opens forwarding only for a coordinator that
answered its `LoginToCoordinator` with success. Nothing to do.

**`NatTypeDetectionClient`.** Stock took `ID_NAT_TYPE_DETECTION_REQUEST` and
`ID_NAT_TYPE_DETECTION_RESULT` from any connected System while a detection ran. A request
made the Peer send a datagram carrying its GUID to an address and port of the sender's
choosing, and a result ended detection with whatever type the sender claimed. Both are now
taken only from the server passed to `DetectNATType`, while that detection runs. From any
other System, or with no detection running, both are consumed and no longer reach
`Receive`. The `ID_NAT_TYPE_DETECTION_RESULT` the plugin generates when detection ends
still does. Nothing to do.

The tests the server runs out of band, from other addresses and ports, can't be tied to
it. While a detection runs, a System that knows the Peer's address can still forge a
`NAT_TYPE_NONE`, `NAT_TYPE_FULL_CONE` or `NAT_TYPE_ADDRESS_RESTRICTED` result that way.

## `Receive` and plugin calls must not overlap

Stock never said which threads may be inside `Receive`, or call a plugin, at the same time.
This fork does ([ADR-0011](docs/adr/0011-plugins-are-driven-from-the-application-thread.md)).
No signature changed.

- **Calls to `Receive` must not overlap.** Any thread may call it, and the next call may
  come from a different thread, but each call returns before the next begins. A handler
  that calls back into the Peer from inside `Receive`, as `RPC4::CallBlocking` does, is
  fine.
- **Call a plugin's own functions only where they cannot overlap `Receive`**, such as
  `Router2::EstablishRouting` from the loop that polls `Receive`. Stock's `Router2` locked
  against such a call from another thread; it no longer does.
- **Attach and detach plugins from that same thread.** A plugin whose
  `UsesReliabilityLayer` returns true, such as `PacketLogger`, is attached or detached only
  while the Peer is stopped: before `Startup` or after `Shutdown`.

A build with assertions on checks the first and the last: `Receive` asserts that no other
thread is inside it, and `AttachPlugin` and `DetachPlugin` assert that such a plugin is not
attached or detached while the Peer is running. A plugin's own functions are not checked.

## Getters answer only for open connections

Stock read the connection records from your thread while the network thread was changing
them, with no lock. Here the network thread publishes a snapshot of the open connections at
the end of every update cycle, and the getters read that
([ADR-0007](docs/adr/0007-the-user-thread-reads-a-published-view.md)). An answer can be up
to one cycle old. The identity, state, ping and clock getters have moved so far:
`GetConnectionState`, `GetIndexFromSystemAddress`, `GetSystemAddressFromIndex`,
`GetGUIDFromIndex`, `GetSystemList`, `NumberOfConnections`, `GetConnectionList`,
`GetGuidFromSystemAddress`, `GetSystemAddressFromGuid`, `GetInternalID`, `GetExternalID`,
`GetMTUSize`, `GetTimeoutTime`, `GetAveragePing`, `GetLastPing`, `GetLowestPing` and
`GetClockDifferential`, as has the clock differential `Receive` subtracts from an
`ID_TIMESTAMP`. The statistics functions ask the network thread instead, and wait for its
answer. `Connect` and `ConnectWithSocket` take their "already connected" answer from the
snapshot too, and the setters that change open connections queue the change for the
network thread. `GetSockets` and `GetSocket` answer without asking the network thread.
What follows changes at runtime, except one return type, which stops a build only in the
narrow cases in the last paragraph.

A handler can trust the snapshot about the Message it is handling, as it could trust the
records in stock. When `Receive` hands out a Message from the network thread, the snapshot
reflects at least the cycle that produced it, so on `ID_NEW_INCOMING_CONNECTION` or
`ID_CONNECTION_REQUEST_ACCEPTED` the new connection is there, and on
`ID_DISCONNECTION_NOTIFICATION` or `ID_CONNECTION_LOST` it's gone. The snapshot can be newer,
so a connection that closed straight after opening can already be gone when its
`ID_NEW_INCOMING_CONNECTION` arrives. Its closing Message follows. A Message made on your
thread for a queued command can arrive before the command runs: `ID_ROUTER_2_REROUTED`
before the connection takes its new address, and the `ID_CONNECTION_LOST` that
`CloseConnection` queues without a notification before the connection closes.

**`GetConnectionState` reports a closed connection as `IS_NOT_CONNECTED`.** Stock returned
`IS_DISCONNECTED` for as long as the closed connection's storage still held its address or
RakNetGUID, until a new connection reused it. That's gone: nothing returns `IS_DISCONNECTED`
any more. The enumerator stays, as a hint you may never see. If you wait for a connection to
end, wait for "not `IS_CONNECTED` and not `IS_DISCONNECTING`", or for `IS_NOT_CONNECTED`, and
not for `IS_DISCONNECTED`.

**A closed connection has no index, address, RakNetGUID or per-connection value.** Stock
fell back to the leftovers of a closed connection when no open one matched, so these getters
went on answering for it after it closed. Now, once a connection is closed:

- `GetIndexFromSystemAddress` returns -1.
- `GetSystemAddressFromGuid` returns `UNASSIGNED_SYSTEM_ADDRESS`, and
  `GetGuidFromSystemAddress` returns `UNASSIGNED_RAKNET_GUID`.
- `GetInternalID` and `GetExternalID` return `UNASSIGNED_SYSTEM_ADDRESS`.
- `GetMTUSize` and `GetTimeoutTime` return the defaults, as for an address never connected.
- `GetStatistics( SystemAddress )` returns 0.
- `GetAveragePing`, `GetLastPing` and `GetLowestPing` return -1, and `GetClockDifferential`
  returns 0, whether you ask by address or by RakNetGUID.

If you need one of these after the connection closes, read it while the connection is open,
or when `ID_DISCONNECTION_NOTIFICATION` or `ID_CONNECTION_LOST` arrives, since
`Packet::systemAddress` and `Packet::guid` carry the identity.

**`GetStatistics` and `GetStatisticsList` wait up to one update cycle.** What they return
is too large to copy into the snapshot every cycle, so each call wakes the network thread
and blocks until it answers, at the end of its current cycle. That's up to one cycle per
call, usually a few milliseconds. A loop that calls `GetStatistics` once per connection
waits once per connection, so call `GetStatisticsList` once instead: it answers for every
connection from one cycle. `StatisticsHistoryPlugin` calls `GetStatisticsList` from its
`Update`, so with it attached every `Receive` waits once too. If the answer takes longer
than `BLOCKING_QUERY_TIMEOUT_MS` (1000 by default, in `RakNetDefines.h`), or the peer is
shut down, the call fails: `GetStatistics` returns 0 or `false`, and `GetStatisticsList`
returns empty lists. That includes `GetStatistics( UNASSIGNED_SYSTEM_ADDRESS )`, which
stock answered even after `Shutdown`. Under `RAKPEER_USER_THREADED`, and from the callback
`SetUserUpdateThread` installs, they answer at once, since the calling thread is the one
that runs the cycle.

**`ALREADY_CONNECTED_TO_ENDPOINT` is best-effort.** `Connect` and `ConnectWithSocket` check
the snapshot, so for up to one cycle the answer can lag. Just after a connection closes they
can still return `ALREADY_CONNECTED_TO_ENDPOINT`. Call again on a later cycle. Just after one
opens they can return `CONNECTION_ATTEMPT_STARTED`. The open connection carries on, and
`Receive` may get `ID_ALREADY_CONNECTED` for the redundant attempt.

**Setters reach open connections one cycle later.** `SetTimeoutTime`,
`SetSplitMessageProgressInterval`, `SetUnreliableTimeout` and `ApplyNetworkSimulator`
used to write into every open connection from your thread. Now they queue the change, and
the network thread applies it at the start of its next cycle, in order with your `Send`
calls. The Peer-wide value changes at once, so `GetTimeoutTime( UNASSIGNED_SYSTEM_ADDRESS )`,
`GetSplitMessageProgressInterval` and `IsNetworkSimulatorActive` answer with it straight
away, and a connection opened afterwards gets it too. `GetTimeoutTime` for an open
connection can return the old value for up to one cycle after `SetTimeoutTime`. If you need
to see it, poll until it shows. Called before `Startup`, the setters change only the
Peer-wide value, which is all they need to do.

**`GetSockets` and `GetSocket` don't block.** Stock queued a question for the network
thread and waited for the answer, which you could lean on to wait out the commands queued
before it. Now `Startup` publishes the bound sockets once it succeeds and `Shutdown` clears
them, so both answer at once, the same way under `RAKPEER_USER_THREADED`, where stock always
returned nothing. To see the effect of a command you queued, such as `ChangeSystemAddress`,
poll the getter that shows it. `GetSocket( UNASSIGNED_SYSTEM_ADDRESS )` is still the first
bound socket, and `GetSocket` for a connection answers from the snapshot. The pointers stay
valid until `Shutdown`, which frees the sockets. Stock's documentation promised a
reference-counted pointer that outlived `Shutdown`, but it never was one. `ReleaseSockets`
still only clears the vector. `GetMyBoundAddress` returns `UNASSIGNED_SYSTEM_ADDRESS` for an
index outside the bound sockets, where stock read past the end of the list.

**`GetGuidFromSystemAddress` returns `RakNetGUID`, not `const RakNetGUID&`.** The answer is a
copy out of the snapshot, so there's nothing for a reference to point at. Code that copies
the result, or binds it to a `const RakNetGUID&`, compiles unchanged. Code that takes its
address, or binds it to `auto&`, doesn't: copy it into a `RakNetGUID` instead. A class of
your own that implements `RakPeerInterface` has to change the return type of its override.

## Replacing a callback waits for the old one

Stock stored the `SetUserUpdateThread` callback and the `SetIncomingDatagramEventHandler`
handler as plain fields, and their setters returned at once. The old callback could still
be running on the network or receive thread, and could be called once more after the setter
returned, so clearing a callback and then freeing what it used was a use-after-free. The
network thread could also call a new update callback with the old data pointer.

Now, when either setter returns, the old callback isn't running and won't be called again
([ADR-0008](docs/adr/0008-a-replaced-callback-has-finished-when-its-setter-returns.md)). A
callback and its data pointer are published together, and everything your thread did before
the setter is visible to the new callback's first call. Three things follow:

- **The setter may block** for as long as a call of the old callback takes to return.
- **A callback may replace or clear itself.** Called from inside the callback it replaces,
  the setter swaps without waiting, and the change applies from the next call. Calling the
  other setter from a callback waits as usual.
- **Don't call a setter while holding something the old callback waits for.** That
  deadlocks. A callback that waits on the thread that clears it has to be released before
  the setter is called. Each callback is held for its whole call, so the update callback
  calling `SetIncomingDatagramEventHandler` while a datagram handler calls
  `SetUserUpdateThread` deadlocks too.

Handler calls on different sockets still overlap. A Peer with no handler installed takes no
lock per datagram, and a datagram that arrives while a handler is being installed may miss
it.

## Timestamped Messages arrive shifted

**`Receive` shifts a Timestamped Message's time instead of byte-swapping it.** For a Message
that starts with `ID_TIMESTAMP`, `Receive` subtracts the sender's clock differential from the
`RakNet::Time` after that byte, so the time reads against your clock. Stock 4.081 did too,
but it reversed that time's bytes before reading it, and `Read`, which converts from network
order, reversed them again. So on a little-endian host, which covers x86 and nearly all ARM,
you read the byte-swapped time minus the differential. Big-endian hosts and
`__BITSTREAM_NATIVE_END` builds were already right. If you worked around the garbage value,
remove the workaround. The fix is on the receiving side and the wire is unchanged, so a stock
peer on the other end is unaffected.

**NAT punchthrough's timed attempts now start.** `NatPunchthroughServer` tells each client
when to start punching in a Timestamped Message. On a little-endian host stock read that time
as one far in the future, so the attempt never started. It now starts at the time the server
named, on the client's clock.

**`MessageFilter` judges a Timestamped Message by its Message ID.** Stock skipped a
`RakNet::TimeMS` instead of a `RakNet::Time`, so it judged a byte of the time, which the
sender chooses. Now it reads the Message ID after the whole time, and your disallowed-message
callback gets that ID, where stock always passed `ID_TIMESTAMP`. A filtered System's
Timestamped Message that is too short to hold a Message ID is disallowed, and the callback
gets `ID_TIMESTAMP`. Stock dropped short ones from every System without calling back; an
unfiltered System's now pass through.

## Router2 and UDPForwarder do what they promised

**`ID_ROUTER_2_FORWARDING_NO_PATH` reaches `Receive`.** `EstablishRouting` is documented to end
in `ID_ROUTER_2_FORWARDING_ESTABLISHED` or `ID_ROUTER_2_FORWARDING_NO_PATH`. Stock's Router2
consumed its own `NO_PATH` before `Receive` returned it, so the source never learned that no
router could reach the endpoint. If you guarded `EstablishRouting` with a timer of your own,
you can drop it.

**A router waits about 3 s for the punch, not 0.3 s.** Before forwarding, the router waits for
the source and endpoint to answer a punch through the new route, and they answer only inside
`Receive`. Stock gave up after eight pings plus 300 ms, so on a LAN any application that went
a third of a second without calling `Receive` lost the route. The margin is now 3 s. A route
that really can't be made is reported that much later, and a source with several routers
spends that much longer on a dead one before trying the next.

**A Source with no Intermediary to ask hears so at once.** Stock's `EstablishRouting` returned
without a word when the Source was connected to nobody. When a forwarded connection lost its
last Intermediary, stock started a re-route with no one to ask and kept it forever. The
application heard only the forwarded connection's own `ID_CONNECTION_LOST`, once it timed
out, and `EstablishRouting` to that Endpoint was ignored from then on. Now Router2 reports
the first with `ID_ROUTER_2_FORWARDING_NO_PATH` and the second with `ID_CONNECTION_LOST`,
straight away. The forwarded connection still times out later and reports its own
`ID_CONNECTION_LOST`, as it does after any re-route that fails. A later `EstablishRouting`
to that Endpoint works.

**A source asks the router with the lowest ping.** A source asks the router whose ping to
the endpoint, multiplied by one more than the forwarding entries it already uses, is lowest,
and the first one it listed if several tie. Stock meant to, but ordered the routers with a
function that put a higher score first in some cases, so which router it asked depended on
the order the pings came back in.

**`UDPForwarder` holds at most the limit it is given.** Stock opened one forwarding entry past
`SetMaxForwardEntries`, so a limit of N held N + 1 pairs. Now it holds N, for `Router2` and
`UDPProxyServer` alike. A pair already forwarded is still found at the limit, so asking for it
again returns `UDPFORWARDER_FORWARDING_ALREADY_EXISTS` with its port. `SetMaxForwardEntries`
takes an `int` instead of an `unsigned short`, and lowering it closes nothing.

**`Router2::SetMaximumForwardingRequests` above 64 takes effect.** Stock never passed the cap
on to its `UDPForwarder`, so past the forwarder's default of 64 (65 pairs, as above) a router
refused new pairs whatever cap you had set. Now every positive cap also sizes the forwarder.

## `ConnectWithSocket` refuses a host it can't resolve

**`ConnectWithSocket` returns `CANNOT_RESOLVE_DOMAIN_NAME` when `host` doesn't resolve.**
Stock ignored the failure, returned `CONNECTION_ATTEMPT_STARTED` and queued an attempt to an
unassigned address, which could never connect. `Connect` already returned
`CANNOT_RESOLVE_DOMAIN_NAME`. If you treat anything but `CONNECTION_ATTEMPT_STARTED` as
failure, nothing to do. If you wait for a Message to learn that a `ConnectWithSocket`
failed, check its return value too.

## Calls given a host that doesn't parse send nothing

**`TCPInterface::Connect` returns `UNASSIGNED_SYSTEM_ADDRESS` for a host that doesn't
parse**, in both the blocking and the non-blocking branch, and queues no failed connection
attempt. Stock connected to whatever address the failed parse left: `0.0.0.0` when
blocking, which on Linux reaches the local machine, and `UNASSIGNED_SYSTEM_ADDRESS` when
not, reported later through `HasFailedConnectionAttempt`. Treat `UNASSIGNED_SYSTEM_ADDRESS`
from a blocking `Connect` as failure, as before. The blocking branch now turns down
`"1.2.3.4|80"`, as the non-blocking one did. Stock took it there and ignored the port,
using `remotePort`.

**`RakPeerInterface::SendTTL` returns `bool`.** It returns false and sends nothing when
`host` doesn't parse, and true otherwise. Stock returned `void` and sent the datagram to
`UNASSIGNED_SYSTEM_ADDRESS`. A class that implements `RakPeerInterface` must change its
override. **`SendOutOfBand` returns false and sends nothing when `host` doesn't parse.**
Stock sent it to `UNASSIGNED_SYSTEM_ADDRESS` and returned true.

**`Ping( "0.0.0.0", 0, ... )` sends the ping.** Stock compared the parsed address to
`UNASSIGNED_SYSTEM_ADDRESS`, which `0.0.0.0` with port 0 equals, and returned false.

## `TCPInterface::Start` fails when it can't listen

**`Start` returns false when its listen socket can't bind or listen.** Stock ignored the
failure and returned true with nothing listening, so every connection to the port was
refused. A failed `Start` leaves the interface stopped, and `Start` may be called again.

**On POSIX the listen socket sets `SO_REUSEADDR`.** A server restarted on its port while
connections there are still closing, in `TIME_WAIT` or `LAST_ACK`, now listens instead of
failing. A port another socket is listening on still fails. Windows is unchanged: it binds
there anyway, and its `SO_REUSEADDR` would let a second socket take the port.

## A non-blocking `TCPInterface::Connect` returns the address it is connecting to

**`Connect( host, port, false, … )` returns the target address once it accepts the attempt**,
the same address `HasCompletedConnectionAttempt` or `HasFailedConnectionAttempt` later
reports it under. Stock returned `UNASSIGNED_SYSTEM_ADDRESS` from every non-blocking call.
Now `UNASSIGNED_SYSTEM_ADDRESS` means the call was turned down: `bindAddress` too long, a
host that doesn't parse, the interface not started or stopping, or no free connection
record. A turned-down call is never reported, so don't wait on the queues for it. The
report of an accepted one may already be queued when `Connect` returns.

A caller that took a result other than `UNASSIGNED_SYSTEM_ADDRESS` from a non-blocking call
to mean "connected" now sees it before the connection is open. Wait for
`HasCompletedConnectionAttempt` instead.

## `SystemAddress::ToString` needs a 68-byte buffer

**Give `ToString( writePort, dest )` a buffer of `SystemAddress::STRING_BUFFER_SIZE`
characters**, here and in `AddressOrGUID`. It holds the longest IPv6 address, a zone, the
port and the terminator, and is the same in both builds:

```cpp
char ipAddressString[SystemAddress::STRING_BUFFER_SIZE];
packet->systemAddress.ToString( false, ipAddressString );
```

Stock's examples, `NatPunchthroughClient` and `Router2` used `char[32]`, which an IPv6
address with few zeros to compress overruns. In the IPv4 build 32 is still enough.

**On Linux an IPv6 address with a zone is written whole.** Stock allowed the address and
zone 45 characters between them and wrote an empty string for anything longer, so a buffer
sized for stock's output can now be too small.

## `SystemAddress` compares and sorts IPv6 addresses correctly

All of this concerns the IPv6 build. The IPv4 build is unchanged.

**`operator<` orders by port, then IPv6 before IPv4, then by the address, lowest first.** In
stock it gave the same answer as `operator>` for two IPv6 addresses on one port, so they
sorted highest first, and an IPv4 and an IPv6 address could each be less than the other. A
`std::map` or `std::set` keyed by `SystemAddress` could then miss entries it held. It now
works with both families in it. Code that depends on the order of such a container sees
IPv6 addresses the other way round. Ports and IPv4 addresses still compare as stored, in
network byte order, so not always by their numeric value.

**`GetLocalIP( 0 )` and `GetInternalID()` can name another address** on a machine with several
IPv6 addresses, because RakNet sorts the machine's addresses with this operator. A global
address, `2xxx::`, now comes before a link-local one, `fe80::`.

**Addresses of different families are never equal**, in `operator==` and
`EqualsExcludingPort`. In stock `0.0.0.0` equalled most IPv6 addresses on the same port, but
only when it was the left operand. The IPv4-mapped address `::ffff:10.0.0.1` and `10.0.0.1`
still differ. Flowinfo and scope ID are ignored as before, so `fe80::1%2` equals `fe80::1%3`.

## Numbers in strings are read whole

Every number RakNet reads from a string is now read with `std::from_chars`, which takes
decimal digits only and reports a value out of range. Stock used `atoi` and `strtoull`,
which skip leading whitespace, accept a sign, stop at the first character that isn't a
digit and truncate or saturate a value out of range. Valid input reads as before.

**`SystemAddress::FromString` returns false for a port that isn't a whole number from 0 to
65535**, and leaves the address unchanged. Stock truncated `"1.2.3.4|70000"` to port 4464
and read `"1.2.3.4|80x"` as port 80. `SetBinaryAddress` does the same. If you build
address strings from user input, check the return value.

**A numeric host longer than the longest address returns false**, and leaves the address
unchanged. The limit is 15 characters for an IPv4 numeric host and 61 for an IPv6 one: an
address, `%` and a zone of up to 15 characters. Stock wrote one byte past a stack buffer. In the
IPv6 build, a numeric zoned literal longer than 45 characters, such as
`ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.255%1`, now parses on Linux. Stock cut it short
and returned false.

**A host is numeric only if it is an address.** The host, everything before the port
delineator, is an IPv4 numeric host if it is a dotted quad of four decimal octets from 0 to
255 without leading zeros, and an IPv6 one if the platform's `inet_pton` accepts it, with an
optional `%` and a zone of up to 15 letters, digits, `.`, `_` and `-`. A zone can name an
interface, `fe80::1%eth0`, where the platform supports it. A numeric host is never looked up
by a resolver. A name whose letters are all a–f, such as `cafe.de`, is now resolved as a
host name. Stock read it as a numeric host, so it failed in the IPv4 build and was held to
the numeric limit in the IPv6 build. A host that contains `:` or whose last label is all
digits, once one trailing dot is dropped, but isn't an address returns false without a
lookup and leaves the address unchanged: `"1.2.3.4.5"`, `"1.2.3.999"`, `"1.2.3.4."`, and
the shorthand, hex and octal forms `127.1`, `0x7f.0.0.1`, `0177.0.0.1`, `010.0.0.1`. Stock's
IPv4 build read `"1.2.3.4.5"` as 255.255.255.255 and returned true, and read the other forms
through `inet_addr`. Its IPv6 build looked them up as names. `255.255.255.255` itself still
parses. `SetBinaryAddress` returns false for an IPv6 address.

**A host name is read up to the port delineator, and the port after it**, in
`SetBinaryAddress` and `FromString` in both builds, so `FromString( "example.com|80" )` sets
port 80. A name of up to 254 characters is resolved whole, and a longer one returns false
and leaves the address unchanged. Stock passed `"name|80"` to the resolver whole, so it
failed, and the IPv6 build cut a name at 45 characters on Linux or 64 on Windows, sometimes
resolving a different name. Any other character stays in the name, so `"example.com 80"`
still fails to resolve. **`SetBinaryAddress` leaves the address unchanged when a name fails
to resolve.** Stock set `UNASSIGNED_SYSTEM_ADDRESS`.

**A numeric host followed by anything but the end of the string or the port delineator
returns false**, and leaves the address unchanged, in `SetBinaryAddress` and `FromString`
in both builds. Stock read a port after a space or any other character when
`RAKNET_SUPPORT_IPV6` is 0, so `"1.2.3.4 80"` and `"1.2.3.4/24"` set ports 80 and 24 and
`FromString( "1.2.3.4:80" )` read port 80 with the default `'|'`. When it is 1, stock
ignored the text after a space or other character that can't be part of an IPv6 address,
and returned true. Surrounding whitespace is not trimmed:
`"1.2.3.4 "`, and so `Connect( "1.2.3.4 ", ... )`, now fails. Pass `':'` to read
`host:port`. An empty host before the delineator, `"|80"`, still sets only the port.

**`SetBinaryAddress` reads the port after `localhost`.** Stock passed the delineator to
`atoi`, so `"localhost:1234"` came out as `127.0.0.1` port 0. It now reads port 1234. A
name that only starts with `localhost`, such as `localhost.localdomain`, now goes to name
resolution like any other host name, instead of being read as `127.0.0.1`.

**`SetBinaryAddress` resolves a host name to its IPv4 address**, the first one
`getaddrinfo` lists, in both builds, and returns false for a name with none. Stock's IPv6
build took the first address of either family, and often failed for a name whose first
address is IPv6, such as `localhost.`. Its IPv4 build used `gethostbyname`, which isn't
thread-safe. **`SetBinaryAddress` sets the IPv4 family whenever it sets the address**, so
`SetBinaryAddress( "1.2.3.4" )` on an IPv6 address gives the IPv4 address 1.2.3.4. Stock
left the family IPv6 and overwrote part of the IPv6 address. An empty host still sets only
the port and keeps an IPv6 address. `SetBinaryAddress` starts Winsock for the lookup itself,
so it resolves a name before any `RakPeer` exists. **`RakNetSocket2::DomainNameToIP` is
removed.** Call `SystemAddress::SetBinaryAddress` or `FromString` instead.

**`RakNetGUID::FromString` returns false unless the whole string is a decimal number below
2^64**, and leaves the GUID unchanged. Stock always returned true for a non-null string, and
read `"abc"` as 0, `"-1"` as 2^64-1 and `"123abc"` as 123. It also reads
`"UNASSIGNED_RAKNET_GUID"`, which `ToString` writes for `UNASSIGNED_RAKNET_GUID`, back as
that GUID. Stock read it as 0.

**`RakNetCommandParser` reads a numeric argument as 0 unless it is a whole number in the
range of the parameter it is passed to.** Stock read `"7x"` as 7, `"-1"` as the largest
value of an unsigned parameter, and truncated `"70000"` for an `unsigned short` to 4464. A
console command with a well-formed number does what it did.

**`RakNetCommandParser`'s `Startup` passes `maxConnections` whole.** Stock cut it to an
`unsigned short` before calling `Startup`, which takes an `unsigned int`, so `"65537"`
started a peer with 1 connection. It now starts one with 65537.

**`ConsoleServer` answers "Invalid index." to a parser number that isn't a whole number.**
Stock read `"1x Command"` as parser 1.

## `BitStream` reads warn when their result is ignored

**Every `BitStream` member that reads and can fail is `[[nodiscard]]`.** That covers
`Read`, `ReadCompressed`, `ReadDelta`, `ReadCompressedDelta`, `ReadBits`, `ReadBit`,
`ReadAligned*`, `ReadCasted`, `ReadBitsFromIntegerRange`, `ReadFloat16`, the vector, quaternion
and matrix reads, and every `Serialize*`, for every type, including `bool`, `SystemAddress`,
`uint24_t`, `RakNetGUID`, `std::string`, `float` and `double`. A short or
malformed stream is reported only by that `false`, and an ignored one leaves the output
unwritten. Code that drops the result now gets a warning (`-Wunused-result` on GCC and Clang,
C4834 on MSVC), and a build that makes warnings errors stops. What `BitStream` reads is
unchanged.

Check the result and give up on the message when it is false. Where the default left in the
output really is the right answer, write `std::ignore = bs.Read( x );` with a comment saying
why. `Read( BitStream* )` and `Read( BitStream& )` copy whatever is left and never fail, so
they are not marked.

**The plugins and `RakPeer` drop a message that is too short for what they read.** Stock
went on with whatever the unread fields held: an uninitialized hash in
`TwoWayAuthentication`, a port or session ID in the NAT and proxy plugins, the ping times
`RakPeer` echoes in the connection handshake. A conforming System never sends one.
`NatPunchthroughClient::OnFailureNotification`, a protected member nothing called, is gone.

**A failed `ReadAlignedBytesSafeAlloc` returns no buffer.** Stock allocated the length the
stream claimed before checking that the bytes were there, and on a short stream returned
false with an unfilled buffer for you to free. Now `*outByteArray` is null and `inputLength`
is 0 on every failure, and nothing is allocated for a short stream. Code that frees the
buffer after a failure still works, since `rakFree_Ex` takes a null pointer.

## `Startup` and `Connect` results warn when ignored

**`StartupResult`, `ConnectionAttemptResult`, `UDPForwarderResult`, `RNS2BindResult` and
`StatisticsHistory::SHErrorCode` are `[[nodiscard]]` types.** Each exists only to say whether
a call worked, so every function that returns one now warns when the result is dropped:
`RakPeerInterface::Startup`, `Connect` and `ConnectWithSocket`,
`UDPForwarder::StartForwarding`, `RNS2_Berkley::Bind` and
`StatisticsHistory::GetHistoryForKey`. A function of your own, or an override, that returns
one of these types warns the same way. The warning is `-Wunused-result` on GCC and Clang and
C4834 on MSVC, and a build that makes warnings errors stops. What the calls do is unchanged.

Compare the result with `RAKNET_STARTED` or `CONNECTION_ATTEMPT_STARTED`. A failed `Startup`
leaves the peer unable to send, and a refused `Connect` sends no request, so nothing arrives
later to tell you. A loop that retries `Connect` while an earlier attempt may still be in
flight can be refused with `CONNECTION_ATTEMPT_ALREADY_IN_PROGRESS` or
`ALREADY_CONNECTED_TO_ENDPOINT`, which mean that attempt is still going or has connected,
so poll on.
`INVALID_PARAMETER` and `CANNOT_RESOLVE_DOMAIN_NAME` do not change on a retry.

## `RakPeerInterface` failure results warn when ignored

**Every `RakPeerInterface` function whose result reports a failure is `[[nodiscard]]`,** on
`RakPeerInterface` and on `RakPeer`. That is `Send` (both), `SendList`, `Ping( host, … )`,
`AdvertiseSystem`, `SendTTL`, `SendOutOfBand`, `GetConnectionList`, both `GetStatistics`,
`AllocatePacket`, `GetSocket`, `GetLocalIP`, `Get64BitUniqueRandomNumber`, and the lookups
that answer a sentinel when the System isn't there: `GetIndexFromSystemAddress`,
`GetSystemAddressFromIndex`, `GetGUIDFromIndex`, `GetGuidFromSystemAddress`,
`GetSystemAddressFromGuid`, `GetInternalID`, `GetExternalID`, `GetMyBoundAddress`,
`GetAveragePing`, `GetLastPing`, `GetLowestPing` and `GetClockDifferential`. Dropping the
result warns as in the entry above: `-Wunused-result` on GCC and Clang, C4834 on MSVC. What
the calls do is unchanged.

Most of these are getters nobody calls for nothing. The ones you will meet are `Send` and
`Ping`. `Send` returns 0 when it refuses the message: an empty or over-`MAXIMUM_MESSAGE_SIZE`
message, an undefined target without `broadcast`, or a stopped Peer. A refused message goes
nowhere, and nothing arrives later to say so. Where a refusal can't happen, or doesn't
matter, write `std::ignore = peer->Send( … );` with a comment saying why. A loop that calls
`GetStatistics` only to wait for an update cycle does the same.

Three plugin calls that went on after their request was refused now fail instead:

- `UDPProxyClient::RequestForwarding` returns false, and adds no outstanding request.
- `UDPProxyServer::LoginToCoordinator` returns false, and a later login to that coordinator
  is not refused as already in progress.
- `NatTypeDetectionClient::DetectNATType` reports `NAT_TYPE_UNKNOWN` at once, as when its
  socket fails to bind, rather than never reporting.

`RakNetCommandParser`'s `Ping2` and `AdvertiseSystem` commands now answer with the call's
result, `true` or `false`, as `Startup` and `IsActive` already did.

`Startup` and `Connect` already warned through their result types, and `Receive`,
`GetConnectionState`, `IsBanned` and the other getters with no failure value are not marked.

## Plugin and TCP failure results warn when ignored

**The plugin, TCP and console calls whose result reports a failure are `[[nodiscard]]`,** as
the `RakPeerInterface` ones are in the entry above:

- `TCPInterface`: `Start`, `Connect`, `SendList` and `AllocatePacket`. `PacketizedTCP`'s
  `SendList` repeats it.
- `TransportInterface::Start`, and its overrides in `TelnetTransport` and `RakNetTransport2`.
- `CommandParserInterface::GetRegisteredCommand`.
- `ConsoleServer::SetTransportProvider`, which now returns a result. See below.
- `MessageFilter::GetSystemFilterSet`.
- `NatPunchthroughClient::OpenNAT`.
- `RPC4`: `RegisterFunction`, `RegisterBlockingFunction` and `CallBlocking`.
- `RelayPlugin::AddParticipantOnServer`.
- `StatisticsHistory`: `AddObject`, `RemoveObject`, `GetObjectIndex`, `AddValueByObjectID`
  and `GetHistorySorted`.
- `TwoWayAuthentication`: `AddPassword` and `Challenge`.
- `UDPProxyClient::RequestForwarding` (both) and `UDPProxyServer::LoginToCoordinator`.
- `PluginInterface2`'s `SendListUnified` and `AllocatePacketUnified`, for a plugin of your own.

`UDPForwarder::StartForwarding` and `StatisticsHistory::GetHistoryForKey` already warned
through their result types. A class of your own that overrides `TransportInterface::Start`,
`TCPInterface::SendList` or `CommandParserInterface::GetRegisteredCommand` should repeat
`[[nodiscard]]`, since an override doesn't inherit it.

**`ConsoleServer::SetTransportProvider` returns `bool`:** the result of the transport's
`Start`, which it dropped before. A transport that failed to start is still the one in use,
so calling `SetTransportProvider` again with it stops it and tries again. A null transport
changes nothing and returns false.

**Check the result of a non-blocking `TCPInterface::Connect` too:** `UNASSIGNED_SYSTEM_ADDRESS`
means it was turned down and nothing will be reported. See
[A non-blocking `TCPInterface::Connect` returns the address it is connecting to](#a-non-blocking-tcpinterfaceconnect-returns-the-address-it-is-connecting-to).

Not marked: `CloseConnection` and the `RPC4` `Unregister…` calls, whose false means there
was nothing left to close or remove; the `Has…` connection-event polls and `Receive`, whose
empty result means no event is queued; and `CommandParserInterface::OnCommand` and the
`PluginInterface2` hooks, which RakNet calls on your code.
