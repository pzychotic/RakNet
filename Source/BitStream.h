/*
 *  Copyright (c) 2014, Oculus VR, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

/// \file BitStream.h
/// \brief This class allows you to write and read native types as a string of bits.
/// \details BitStream is used extensively throughout RakNet and is designed to be used by users as well.
///

#pragma once

#include <algorithm>
#include <cmath>
#include <cfloat>
#include <cstddef>
#include <string>
#include <type_traits>
#include "RakMemoryOverride.h"
#include "RakNetDefines.h"
#include "Export.h"
#include "RakNetTypes.h"
#include "RakAssert.h"

namespace RakNet {

/// This class allows you to write and read native types as a string of bits.  BitStream is used extensively throughout RakNet and is designed to be used by users as well.
/// \sa BitStreamSample.txt
class RAK_DLL_EXPORT BitStream
{

public:
    // GetInstance() and DestroyInstance(instance*)
    STATIC_FACTORY_DECLARATIONS( BitStream )

    /// Default Constructor
    BitStream();

    /// \brief Create the bitstream, with some number of bytes to immediately allocate.
    /// \details There is no benefit to calling this, unless you know exactly how many bytes you need and it is greater than BITSTREAM_STACK_ALLOCATION_SIZE.
    /// In that case all it does is save you one or more realloc calls.
    /// \param[in] initialBytesToAllocate the number of bytes to pre-allocate.
    BitStream( const unsigned int initialBytesToAllocate );

    /// \brief Initialize the BitStream, immediately setting the data it contains to a predefined pointer.
    /// \details Set \a _copyData to true if you want to make an internal copy of the data you are passing. Set it to false to just save a pointer to the data.
    /// You shouldn't call Write functions with \a _copyData as false, as this will write to unallocated memory
    /// 99% of the time you will use this function to cast Packet::data to a bitstream for reading, in which case you should write something as follows:
    /// \code
    /// BitStream bs(packet->data, packet->length, false);
    /// \endcode
    /// \param[in] _data An array of bytes.
    /// \param[in] lengthInBytes Size of the \a _data.
    /// \param[in] _copyData true or false to make a copy of \a _data or not.
    BitStream( unsigned char* _data, const unsigned int lengthInBytes, bool _copyData );

    // Destructor
    ~BitStream();

    /// Resets the bitstream for reuse.
    void Reset( void );

    /// \brief Bidirectional serialize/deserialize any integral type to/from a bitstream.
    /// \details Undefine __BITSTREAM_NATIVE_END if you need endian swapping.
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] inOutTemplateVar The value to write
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    template<class templateType>
    [[nodiscard]] bool Serialize( bool writeToBitstream, templateType& inOutTemplateVar );

    /// \brief Bidirectional serialize/deserialize any integral type to/from a bitstream.
    /// \details If the current value is different from the last value
    /// the current value will be written.  Otherwise, a single bit will be written
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] inOutCurrentValue The current value to write
    /// \param[in] lastValue The last value to compare against.  Only used if \a writeToBitstream is true.
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    template<class templateType>
    [[nodiscard]] bool SerializeDelta( bool writeToBitstream, templateType& inOutCurrentValue, const templateType& lastValue );

    /// \brief Bidirectional version of SerializeDelta when you don't know what the last value is, or there is no last value.
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] inOutCurrentValue The current value to write
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    template<class templateType>
    [[nodiscard]] bool SerializeDelta( bool writeToBitstream, templateType& inOutCurrentValue );

    /// \brief Bidirectional serialize/deserialize any integral type to/from a bitstream.
    /// \details Undefine __BITSTREAM_NATIVE_END if you need endian swapping.
    /// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
    /// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
    /// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] inOutTemplateVar The value to write
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    template<class templateType>
    [[nodiscard]] bool SerializeCompressed( bool writeToBitstream, templateType& inOutTemplateVar );

    /// \brief Bidirectional serialize/deserialize any integral type to/from a bitstream.
    /// \details If the current value is different from the last value
    /// the current value will be written.  Otherwise, a single bit will be written
    /// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
    /// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
    /// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] inOutCurrentValue The current value to write
    /// \param[in] lastValue The last value to compare against.  Only used if \a writeToBitstream is true.
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    template<class templateType>
    [[nodiscard]] bool SerializeCompressedDelta( bool writeToBitstream, templateType& inOutCurrentValue, const templateType& lastValue );

    /// \brief Save as SerializeCompressedDelta(templateType &currentValue, const templateType &lastValue) when we have an unknown second parameter
    /// \return true on data read. False on insufficient data in bitstream
    template<class templateType>
    [[nodiscard]] bool SerializeCompressedDelta( bool writeToBitstream, templateType& inOutTemplateVar );

    /// \brief Bidirectional serialize/deserialize an array or casted stream or raw data.  This does NOT do endian swapping.
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] inOutByteArray a byte buffer
    /// \param[in] numberOfBytes the size of \a input in bytes
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    [[nodiscard]] bool Serialize( bool writeToBitstream, char* inOutByteArray, const unsigned int numberOfBytes );

    /// \brief Serialize a float into 2 bytes, spanning the range between \a floatMin and \a floatMax
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] inOutFloat The float to write
    /// \param[in] floatMin Predetermined minimum value of f
    /// \param[in] floatMax Predetermined maximum value of f
    [[nodiscard]] bool SerializeFloat16( bool writeToBitstream, float& inOutFloat, float floatMin, float floatMax );

    /// Serialize one type casted to another (smaller) type, to save bandwidth
    /// serializationType should be uint8_t, uint16_t, uint24_t, or uint32_t
    /// Example: int num=53; SerializeCasted<uint8_t>(true, num); would use 1 byte to write what would otherwise be an integer (4 or 8 bytes)
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] value The value to serialize
    template<class serializationType, class sourceType>
    [[nodiscard]] bool SerializeCasted( bool writeToBitstream, sourceType& value );

    /// Given the minimum and maximum values for an integer type, figure out the minimum number of bits to represent the range
    /// Then serialize only those bits
    /// \note A static is used so that the required number of bits for (maximum-minimum) is only calculated once. This does require that \a minimum and \maximum are fixed values for a given line of code for the life of the program
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] value Integer value to write, which should be between \a minimum and \a maximum
    /// \param[in] minimum Minimum value of \a value
    /// \param[in] maximum Maximum value of \a value
    /// \param[in] allowOutsideRange If true, all sends will take an extra bit, however value can deviate from outside \a minimum and \a maximum. If false, will assert if the value deviates
    template<class templateType>
    [[nodiscard]] bool SerializeBitsFromIntegerRange( bool writeToBitstream, templateType& value, const templateType minimum, const templateType maximum, bool allowOutsideRange = false );
    /// \param[in] requiredBits Primarily for internal use, called from above function() after calculating number of bits needed to represent maximum-minimum
    template<class templateType>
    [[nodiscard]] bool SerializeBitsFromIntegerRange( bool writeToBitstream, templateType& value, const templateType minimum, const templateType maximum, const int requiredBits, bool allowOutsideRange = false );

    /// \brief Bidirectional serialize/deserialize a normalized 3D vector, using (at most) 4 bytes + 3 bits instead of 12-24 bytes.
    /// \details Will further compress y or z axis aligned vectors.
    /// Accurate to 1/32767.5.
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] x x
    /// \param[in] y y
    /// \param[in] z z
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    template<class templateType> // templateType for this function must be a float or double
    [[nodiscard]] bool SerializeNormVector( bool writeToBitstream, templateType& x, templateType& y, templateType& z );

    /// \brief Bidirectional serialize/deserialize a vector, using 10 bytes instead of 12.
    /// \details Loses accuracy to about 3/10ths and only saves 2 bytes, so only use if accuracy is not important.
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] x x
    /// \param[in] y y
    /// \param[in] z z
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    template<class templateType> // templateType for this function must be a float or double
    [[nodiscard]] bool SerializeVector( bool writeToBitstream, templateType& x, templateType& y, templateType& z );

    /// \brief Bidirectional serialize/deserialize a normalized quaternion in 6 bytes + 4 bits instead of 16 bytes. Slightly lossy.
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] w w
    /// \param[in] x x
    /// \param[in] y y
    /// \param[in] z z
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    template<class templateType> // templateType for this function must be a float or double
    [[nodiscard]] bool SerializeNormQuat( bool writeToBitstream, templateType& w, templateType& x, templateType& y, templateType& z );

    /// \brief Bidirectional serialize/deserialize an orthogonal matrix by creating a quaternion, and writing 3 components of the quaternion in 2 bytes each.
    /// \details Use 6 bytes instead of 36
    /// Lossy, although the result is renormalized
    /// \return true on success, false on failure.
    template<class templateType> // templateType for this function must be a float or double
    [[nodiscard]] bool SerializeOrthMatrix(
        bool writeToBitstream,
        templateType& m00, templateType& m01, templateType& m02,
        templateType& m10, templateType& m11, templateType& m12,
        templateType& m20, templateType& m21, templateType& m22 );

    /// \brief Bidirectional serialize/deserialize numberToSerialize bits to/from the input.
    /// \details Right aligned data means in the case of a partial byte, the bits are aligned
    /// from the right (bit 0) rather than the left (as in the normal
    /// internal representation) You would set this to true when
    /// writing user data, and false when copying bitstream data, such
    /// as writing one bitstream to another
    /// \param[in] writeToBitstream true to write from your data to this bitstream.  False to read from this bitstream and write to your data
    /// \param[in] inOutByteArray The data
    /// \param[in] numberOfBitsToSerialize The number of bits to write
    /// \param[in] rightAlignedBits if true data will be right aligned
    /// \return true if \a writeToBitstream is true.  true if \a writeToBitstream is false and the read was successful.  false if \a writeToBitstream is false and the read was not successful.
    [[nodiscard]] bool SerializeBits( bool writeToBitstream, unsigned char* inOutByteArray, const BitSize_t numberOfBitsToSerialize, const bool rightAlignedBits = true );

    /// \brief Write any integral type to a bitstream.
    /// \details Undefine __BITSTREAM_NATIVE_END if you need endian swapping.
    /// \param[in] inTemplateVar The value to write
    /// \note A bool is one bit. A SystemAddress is its IP version, then an IPv4 address inverted bit by
    /// bit and its port, or the raw IPv6 sockaddr; none of it is endian swapped. A uint24_t is
    /// three bytes, byte-aligned and little-endian. A RakNetGUID is its uint64_t. A std::string
    /// is Serialize( const std::string& ).
    template<class templateType>
    void Write( const templateType& inTemplateVar );

    /// \brief Raw character buffers cannot be written with the one-argument Write().
    /// \details Upstream RakNet had non-template Write() overloads for char*,
    /// unsigned char* and their const spellings, which serialized the pointed-to
    /// string in RakString's length-prefixed form. Those overloads are gone. The
    /// replacement is Write( std::string ), which produces that same wire format.
    ///
    /// Without these deletions neither call fails - both silently mis-encode.
    /// Write( "hello" ) deduces templateType = char[6] and writes six raw bytes
    /// with no length prefix (byte-reversed on a big-endian target), and
    /// Write( p ) for a char* p deduces templateType = char* and writes the
    /// pointer value itself onto the wire.
    ///
    /// Deleting is deliberate, rather than restoring the old overloads with
    /// std::string semantics: it forces every call site to be looked at, because
    /// a caller who meant "the bytes at p" wanted Write( p, length ) and not the
    /// string form. That makes it a source break against stock 4.081, and it is
    /// the end state rather than a step towards restoring Write( const char* ).
    ///
    /// Write a std::string instead:  Write( std::string( s ) )
    /// ...or, for a raw byte range:  Write( s, lengthInBytes )
    ///
    /// WriteDelta() and Serialize() forward a raw buffer straight into Write(),
    /// so they inherit these deletions and are compile errors as well; the
    /// diagnostic names the deleted Write() and points inside BitStream.h rather
    /// than at the call site, which is worse advice but not a hazard. The one
    /// write-side entry point that does *not* forward to Write() is
    /// WriteCompressed(), which is guarded separately below.
    ///
    /// The unused trailing parameter exists to get the advice above into the
    /// compiler diagnostic. C++17 has no `= delete( "reason" )` and every compiler
    /// prints the deleted function's *signature*, so the alternative is spelled in
    /// the tag type's name: the error reads `Write(const char *,
    /// Write_a_std_string_instead): function was explicitly deleted`. It is
    /// defaulted, so these still match a one-argument call, and it is taken by
    /// value rather than as a pointer so that nothing converts to it: a trailing
    /// `Write_a_std_string_instead* = nullptr` would make `Write( buffer, 0 )`
    /// ambiguous against the byte-range overload below, because a literal 0
    /// converts to unsigned int and to a pointer equally well.
    struct Write_a_std_string_instead
    {
    };
    template<std::size_t N>
    void Write( const char ( &inputByteArray )[N], Write_a_std_string_instead = {} ) = delete;
    template<std::size_t N>
    void Write( const unsigned char ( &inputByteArray )[N], Write_a_std_string_instead = {} ) = delete;
    void Write( char* inputByteArray, Write_a_std_string_instead = {} ) = delete;
    void Write( const char* inputByteArray, Write_a_std_string_instead = {} ) = delete;
    void Write( unsigned char* inputByteArray, Write_a_std_string_instead = {} ) = delete;
    void Write( const unsigned char* inputByteArray, Write_a_std_string_instead = {} ) = delete;

    /// \brief Wide character buffers likewise, which upstream's fifth overload took.
    /// \details There is no wide-string serializer in this fork - RakWString went
    /// with RakString and nothing replaced it - so the caller has to decide on an
    /// encoding and write a std::string, rather than have one silently chosen for
    /// them. Deleted for the same reason as the narrow spellings above: without it
    /// Write( L"hello" ) writes the code units raw and Write( wcharPtr ) writes the
    /// pointer value.
    template<std::size_t N>
    void Write( const wchar_t ( &inputByteArray )[N], Write_a_std_string_instead = {} ) = delete;
    void Write( wchar_t* inputByteArray, Write_a_std_string_instead = {} ) = delete;
    void Write( const wchar_t* inputByteArray, Write_a_std_string_instead = {} ) = delete;

    /// \brief Write the dereferenced pointer to any integral type to a bitstream.
    /// \details Undefine __BITSTREAM_NATIVE_END if you need endian swapping.
    /// \param[in] inTemplateVar The value to write
    template<class templateType>
    void WritePtr( templateType* inTemplateVar );

    /// \brief Write any integral type to a bitstream.
    /// \details If the current value is different from the last value
    /// the current value will be written.  Otherwise, a single bit will be written
    /// \param[in] currentValue The current value to write
    /// \param[in] lastValue The last value to compare against
    /// \note A bool is written as Write( bool ) alone, with no changed bit.
    template<class templateType>
    void WriteDelta( const templateType& currentValue, const templateType& lastValue );

    /// \brief WriteDelta when you don't know what the last value is, or there is no last value.
    /// \param[in] currentValue The current value to write
    template<class templateType>
    void WriteDelta( const templateType& currentValue );

    /// \brief Write any integral type to a bitstream.
    /// \details Undefine __BITSTREAM_NATIVE_END if you need endian swapping.
    /// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
    /// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
    /// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
    /// \param[in] inTemplateVar The value to write
    /// \note A bool, SystemAddress, uint24_t or RakNetGUID is written as Write() writes it. A float or
    /// double in [-1, 1] is a uint16_t or uint32_t. A std::string is SerializeCompressed().
    template<class templateType>
    void WriteCompressed( const templateType& inTemplateVar );

    /// \brief Raw character buffers cannot be written with the one-argument WriteCompressed() either.
    /// \details Same hazard, same fix, same tag type as the deleted Write()
    /// overloads above - see the commentary there for why deleting is the end
    /// state rather than restoring std::string semantics. WriteCompressed() needs
    /// its own set because it does not forward to Write(): it reaches the primary
    /// template directly, so an unguarded spelling compresses the pointer value
    /// itself, or the raw code units of a literal, onto the wire.
    ///
    /// Write a std::string instead:  WriteCompressed( std::string( s ) )
    ///
    /// There is no compressed raw-byte-range form to point at: the three-argument
    /// WriteCompressed( bytes, sizeInBits, unsignedData ) is private. A caller who
    /// meant the bytes at p rather than the string wants Write( p, lengthInBytes ),
    /// which is uncompressed.
    ///
    /// These replace two declared-but-undefined explicit specializations for
    /// `const char* const&` and `const unsigned char* const&`, which produced a
    /// link error naming a mangled symbol for exactly those two spellings and let
    /// every other one - `char*`, `unsigned char*`, `wchar_t*`, a string literal -
    /// through to the primary template to mis-encode silently.
    ///
    /// WriteCompressedDelta() forwards here and so is a compile error too, with
    /// the diagnostic reported inside BitStream.h; SerializeCompressed( true, p )
    /// likewise, from this branch. Neither needs its own entry.
    template<std::size_t N>
    void WriteCompressed( const char ( &inputByteArray )[N], Write_a_std_string_instead = {} ) = delete;
    template<std::size_t N>
    void WriteCompressed( const unsigned char ( &inputByteArray )[N], Write_a_std_string_instead = {} ) = delete;
    template<std::size_t N>
    void WriteCompressed( const wchar_t ( &inputByteArray )[N], Write_a_std_string_instead = {} ) = delete;
    void WriteCompressed( char* inputByteArray, Write_a_std_string_instead = {} ) = delete;
    void WriteCompressed( const char* inputByteArray, Write_a_std_string_instead = {} ) = delete;
    void WriteCompressed( unsigned char* inputByteArray, Write_a_std_string_instead = {} ) = delete;
    void WriteCompressed( const unsigned char* inputByteArray, Write_a_std_string_instead = {} ) = delete;
    void WriteCompressed( wchar_t* inputByteArray, Write_a_std_string_instead = {} ) = delete;
    void WriteCompressed( const wchar_t* inputByteArray, Write_a_std_string_instead = {} ) = delete;

    /// \brief Write any integral type to a bitstream.
    /// \details If the current value is different from the last value
    /// the current value will be written.  Otherwise, a single bit will be written
    /// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
    /// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
    /// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
    /// \param[in] currentValue The current value to write
    /// \param[in] lastValue The last value to compare against
    /// \note A bool is written as Write( bool ) alone, with no changed bit.
    template<class templateType>
    void WriteCompressedDelta( const templateType& currentValue, const templateType& lastValue );

    /// \brief Save as WriteCompressedDelta(const templateType &currentValue, const templateType &lastValue) when we have an unknown second parameter
    /// \note A bool is written as Write( bool ) alone, with no changed bit.
    template<class templateType>
    void WriteCompressedDelta( const templateType& currentValue );

    /// \brief Read any integral type from a bitstream.
    /// \details Define __BITSTREAM_NATIVE_END if you need endian swapping.
    /// \param[in] outTemplateVar The value to read
    /// \return true on success, false on failure.
    /// \note Reads a bool, SystemAddress, uint24_t, RakNetGUID or std::string in the form Write() gives it.
    template<class templateType>
    [[nodiscard]] bool Read( templateType& outTemplateVar );

    /// \brief Raw character pointers cannot be read into with the one-argument Read().
    /// \details The mirror of the deleted Write() overloads above, and deleted for
    /// the same reason: Read( p ) for a char* p deduces templateType = char* and
    /// reads sizeof(void*) bytes over the *pointer variable* rather than into the
    /// buffer it points at. The caller either wanted the string - Read( std::string& ),
    /// which decodes what Write( std::string ) produced - or a raw byte range, which
    /// is Read( char* output, unsigned int numberOfBytes ).
    ///
    /// The tag type is a separate one from the write side on purpose. A diagnostic
    /// for a failed Read() that reads `Write_a_std_string_instead` gives the caller
    /// the wrong advice; what they want is Read( std::string& ).
    ///
    /// These replace two declared-but-undefined explicit specializations for
    /// `char*&` and `unsigned char*&`, which failed at link time with a mangled
    /// symbol and no mention of std::string, and which missed `const char*&` and
    /// `wchar_t*&` entirely - those reached the primary template and overwrote the
    /// pointer variable.
    ///
    /// The parameter is a reference, so Read( charPtr ) for a char* lvalue selects
    /// the char*& entry; const char*& needs its own, because a char* lvalue does not
    /// bind to it and deduction produces it separately.
    ///
    /// ReadDelta() forwards here and so is a compile error too, with the diagnostic
    /// reported inside BitStream.h; it does not need its own entry.
    ///
    /// Taken by value and defaulted for the reasons spelled out on the Write()
    /// deletions; in particular this must not make Read( buffer, 0 ) ambiguous
    /// against the byte-range overload below.
    struct Read_a_std_string_instead
    {
    };
    bool Read( char*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool Read( const char*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool Read( unsigned char*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool Read( const unsigned char*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool Read( wchar_t*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool Read( const wchar_t*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;

    /// \brief Read any integral type from a bitstream.
    /// \details If the written value differed from the value compared against in the write function,
    /// var will be updated.  Otherwise it will retain the current value.
    /// ReadDelta is only valid from a previous call to WriteDelta
    /// \param[in] outTemplateVar The value to read
    /// \return true on success, false on failure.
    /// \note A bool is read as Read( bool ) alone, with no changed bit.
    template<class templateType>
    [[nodiscard]] bool ReadDelta( templateType& outTemplateVar );

    /// \brief Read any integral type from a bitstream.
    /// \details Undefine __BITSTREAM_NATIVE_END if you need endian swapping.
    /// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
    /// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
    /// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
    /// \param[in] outTemplateVar The value to read
    /// \return true on success, false on failure.
    /// \note Reads a bool, SystemAddress, uint24_t, RakNetGUID, float, double or std::string in the form
    /// WriteCompressed() gives it.
    template<class templateType>
    [[nodiscard]] bool ReadCompressed( templateType& outTemplateVar );

    /// \brief Raw character pointers cannot be read into with the one-argument ReadCompressed() either.
    /// \details Same hazard and same fix as the deleted Read() overloads above.
    /// These replace declared-but-undefined specializations for `char*&` and
    /// `unsigned char*&`; `wchar_t*&` was missed by those and mis-decoded silently.
    ///
    /// Read a std::string instead:  ReadCompressed( std::string& )
    ///
    /// As on the write side there is no compressed raw-byte-range form to point at -
    /// the three-argument ReadCompressed( bytes, sizeInBits, unsignedData ) is
    /// private - so a caller who meant the bytes wants Read( output, numberOfBytes ),
    /// which is uncompressed.
    ///
    /// ReadCompressedDelta() and SerializeCompressed( false, p ) forward here and
    /// are compile errors through these; neither needs its own entry.
    bool ReadCompressed( char*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool ReadCompressed( const char*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool ReadCompressed( unsigned char*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool ReadCompressed( const unsigned char*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool ReadCompressed( wchar_t*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;
    bool ReadCompressed( const wchar_t*& outTemplateVar, Read_a_std_string_instead = {} ) = delete;

    /// \brief Read any integral type from a bitstream.
    /// \details If the written value differed from the value compared against in the write function,
    /// var will be updated.  Otherwise it will retain the current value.
    /// the current value will be updated.
    /// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
    /// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
    /// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
    /// ReadCompressedDelta is only valid from a previous call to WriteDelta
    /// \param[in] outTemplateVar The value to read
    /// \return true on success, false on failure.
    /// \note A bool is read as Read( bool ) alone, with no changed bit.
    template<class templateType>
    [[nodiscard]] bool ReadCompressedDelta( templateType& outTemplateVar );

    /// \brief Read one bitstream to another.
    /// \param[in] numberOfBits bits to read
    /// \param bitStream the bitstream to read into from
    /// \return true on success, false on failure.
    [[nodiscard]] bool Read( BitStream* bitStream, BitSize_t numberOfBits );
    [[nodiscard]] bool Read( BitStream& bitStream, BitSize_t numberOfBits );

    /// \brief Read whatever is left of this bitstream into another.
    /// \param bitStream the bitstream to read into
    /// \return true; copying what is left cannot fail.
    bool Read( BitStream* bitStream );
    bool Read( BitStream& bitStream );

    /// \brief Write an array or casted stream or raw data.  This does NOT do endian swapping.
    /// \param[in] inputByteArray a byte buffer
    /// \param[in] numberOfBytes the size of \a input in bytes
    void Write( const char* inputByteArray, const unsigned int numberOfBytes );

    /// \brief Write one bitstream to another.
    /// \param[in] numberOfBits bits to write
    /// \param bitStream the bitstream to copy from
    void Write( BitStream* bitStream, BitSize_t numberOfBits );
    void Write( BitStream* bitStream );
    void Write( BitStream& bitStream, BitSize_t numberOfBits );
    void Write( BitStream& bitStream );

    /// \brief Write a float into 2 bytes, spanning the range between \a floatMin and \a floatMax
    /// \param[in] x The float to write
    /// \param[in] floatMin Predetermined minimum value of f
    /// \param[in] floatMax Predetermined maximum value of f
    void WriteFloat16( float x, float floatMin, float floatMax );

    /// Write one type serialized as another (smaller) type, to save bandwidth
    /// serializationType should be uint8_t, uint16_t, uint24_t, or uint32_t
    /// Example: int num=53; WriteCasted<uint8_t>(num); would use 1 byte to write what would otherwise be an integer (4 or 8 bytes)
    /// \param[in] value The value to write
    template<class serializationType, class sourceType>
    void WriteCasted( const sourceType& value );

    /// Given the minimum and maximum values for an integer type, figure out the minimum number of bits to represent the range
    /// Then write only those bits
    /// \note A static is used so that the required number of bits for (maximum-minimum) is only calculated once. This does require that \a minimum and \maximum are fixed values for a given line of code for the life of the program
    /// \param[in] value Integer value to write, which should be between \a minimum and \a maximum
    /// \param[in] minimum Minimum value of \a value
    /// \param[in] maximum Maximum value of \a value
    /// \param[in] allowOutsideRange If true, all sends will take an extra bit, however value can deviate from outside \a minimum and \a maximum. If false, will assert if the value deviates. This should match the corresponding value passed to Read().
    template<class templateType>
    void WriteBitsFromIntegerRange( const templateType value, const templateType minimum, const templateType maximum, bool allowOutsideRange = false );
    /// \param[in] requiredBits Primarily for internal use, called from above function() after calculating number of bits needed to represent maximum-minimum
    template<class templateType>
    void WriteBitsFromIntegerRange( const templateType value, const templateType minimum, const templateType maximum, const int requiredBits, bool allowOutsideRange = false );

    /// \brief Write a normalized 3D vector, using (at most) 4 bytes + 3 bits instead of 12-24 bytes.
    /// \details Will further compress y or z axis aligned vectors.
    /// Accurate to 1/32767.5.
    /// \param[in] x x
    /// \param[in] y y
    /// \param[in] z z
    template<class templateType> // templateType for this function must be a float or double
    void WriteNormVector( templateType x, templateType y, templateType z );

    /// \brief Write a vector, using 10 bytes instead of 12.
    /// \details Loses accuracy to about 3/10ths and only saves 2 bytes,
    /// so only use if accuracy is not important.
    /// \param[in] x x
    /// \param[in] y y
    /// \param[in] z z
    template<class templateType> // templateType for this function must be a float or double
    void WriteVector( templateType x, templateType y, templateType z );

    /// \brief Write a normalized quaternion in 6 bytes + 4 bits instead of 16 bytes.  Slightly lossy.
    /// \param[in] w w
    /// \param[in] x x
    /// \param[in] y y
    /// \param[in] z z
    template<class templateType> // templateType for this function must be a float or double
    void WriteNormQuat( templateType w, templateType x, templateType y, templateType z );

    /// \brief Write an orthogonal matrix by creating a quaternion, and writing 3 components of the quaternion in 2 bytes each.
    /// \details Use 6 bytes instead of 36
    /// Lossy, although the result is renormalized
    template<class templateType> // templateType for this function must be a float or double
    void WriteOrthMatrix(
        templateType m00, templateType m01, templateType m02,
        templateType m10, templateType m11, templateType m12,
        templateType m20, templateType m21, templateType m22 );

    /// \brief Read an array or casted stream of byte.
    /// \details The array is raw data. There is no automatic endian conversion with this function
    /// \param[in] output The result byte array. It should be larger than @em numberOfBytes.
    /// \param[in] numberOfBytes The number of byte to read
    /// \return true on success false if there is some missing bytes.
    [[nodiscard]] bool Read( char* output, const unsigned int numberOfBytes );

    /// \brief Read a float into 2 bytes, spanning the range between \a floatMin and \a floatMax
    /// \param[in] outFloat The float to read
    /// \param[in] floatMin Predetermined minimum value of f
    /// \param[in] floatMax Predetermined maximum value of f
    [[nodiscard]] bool ReadFloat16( float& outFloat, float floatMin, float floatMax );

    /// Read one type serialized to another (smaller) type, to save bandwidth
    /// serializationType should be uint8_t, uint16_t, uint24_t, or uint32_t
    /// Example: int num; ReadCasted<uint8_t>(num); would read 1 bytefrom the stream, and put the value in an integer
    /// \param[in] value The value to write
    template<class serializationType, class sourceType>
    [[nodiscard]] bool ReadCasted( sourceType& value );

    /// Given the minimum and maximum values for an integer type, figure out the minimum number of bits to represent the range
    /// Then read only those bits
    /// \note A static is used so that the required number of bits for (maximum-minimum) is only calculated once. This does require that \a minimum and \maximum are fixed values for a given line of code for the life of the program
    /// \param[in] value Integer value to read, which should be between \a minimum and \a maximum
    /// \param[in] minimum Minimum value of \a value
    /// \param[in] maximum Maximum value of \a value
    /// \param[in] allowOutsideRange If true, all sends will take an extra bit, however value can deviate from outside \a minimum and \a maximum. If false, will assert if the value deviates. This should match the corresponding value passed to Write().
    template<class templateType>
    [[nodiscard]] bool ReadBitsFromIntegerRange( templateType& value, const templateType minimum, const templateType maximum, bool allowOutsideRange = false );
    /// \param[in] requiredBits Primarily for internal use, called from above function() after calculating number of bits needed to represent maximum-minimum
    template<class templateType>
    [[nodiscard]] bool ReadBitsFromIntegerRange( templateType& value, const templateType minimum, const templateType maximum, const int requiredBits, bool allowOutsideRange = false );

    /// \brief Read a normalized 3D vector, using (at most) 4 bytes + 3 bits instead of 12-24 bytes.
    /// \details Will further compress y or z axis aligned vectors.
    /// Accurate to 1/32767.5.
    /// \param[in] x x
    /// \param[in] y y
    /// \param[in] z z
    /// \return true on success, false on failure.
    template<class templateType> // templateType for this function must be a float or double
    [[nodiscard]] bool ReadNormVector( templateType& x, templateType& y, templateType& z );

    /// \brief Read 3 floats or doubles, using 10 bytes, where those float or doubles comprise a vector.
    /// \details Loses accuracy to about 3/10ths and only saves 2 bytes,
    /// so only use if accuracy is not important.
    /// \param[in] x x
    /// \param[in] y y
    /// \param[in] z z
    /// \return true on success, false on failure.
    template<class templateType> // templateType for this function must be a float or double
    [[nodiscard]] bool ReadVector( templateType& x, templateType& y, templateType& z );

    /// \brief Read a normalized quaternion in 6 bytes + 4 bits instead of 16 bytes.
    /// \param[in] w w
    /// \param[in] x x
    /// \param[in] y y
    /// \param[in] z z
    /// \return true on success, false on failure.
    template<class templateType> // templateType for this function must be a float or double
    [[nodiscard]] bool ReadNormQuat( templateType& w, templateType& x, templateType& y, templateType& z );

    /// \brief Read an orthogonal matrix from a quaternion, reading 3 components of the quaternion in 2 bytes each and extrapolatig the 4th.
    /// \details Use 6 bytes instead of 36
    /// Lossy, although the result is renormalized
    /// \return true on success, false on failure.
    template<class templateType> // templateType for this function must be a float or double
    [[nodiscard]] bool ReadOrthMatrix(
        templateType& m00, templateType& m01, templateType& m02,
        templateType& m10, templateType& m11, templateType& m12,
        templateType& m20, templateType& m21, templateType& m22 );

    /// \brief Sets the read pointer back to the beginning of your data.
    void ResetReadPointer( void );

    /// \brief Sets the write pointer back to the beginning of your data.
    void ResetWritePointer( void );

    /// \brief This is good to call when you are done with the stream to make
    /// sure you didn't leave any data left over void
    void AssertStreamEmpty( void );

    /// \brief RAKNET_DEBUG_PRINTF the bits in the stream.  Great for debugging.
    void PrintBits( char* out ) const;
    void PrintBits( void ) const;
    void PrintHex( char* out ) const;
    void PrintHex( void ) const;

    /// \brief Ignore data we don't intend to read
    /// \param[in] numberOfBits The number of bits to ignore
    void IgnoreBits( const BitSize_t numberOfBits );

    /// \brief Ignore data we don't intend to read
    /// \param[in] numberOfBits The number of bytes to ignore
    void IgnoreBytes( const unsigned int numberOfBytes );

    /// \brief Move the write pointer to a position on the array.
    /// \param[in] offset the offset from the start of the array.
    /// \attention
    /// \details Dangerous if you don't know what you are doing!
    /// For efficiency reasons you can only write mid-stream if your data is byte aligned.
    void SetWriteOffset( const BitSize_t offset );

    /// \brief Returns the length in bits of the stream
    inline BitSize_t GetNumberOfBitsUsed( void ) const { return GetWriteOffset(); }
    inline BitSize_t GetWriteOffset( void ) const { return numberOfBitsUsed; }

    /// \brief Returns the length in bytes of the stream
    inline BitSize_t GetNumberOfBytesUsed( void ) const { return BitsToBytes( numberOfBitsUsed ); }

    /// \brief Returns the number of bits into the stream that we have read
    inline BitSize_t GetReadOffset( void ) const { return readOffset; }

    /// \brief Sets the read bit index
    void SetReadOffset( const BitSize_t newReadOffset ) { readOffset = newReadOffset; }

    /// \brief Returns the number of bits left in the stream that haven't been read
    inline BitSize_t GetNumberOfUnreadBits( void ) const { return numberOfBitsUsed - readOffset; }

    /// \brief Makes a copy of the internal data for you \a _data will point to
    /// the stream. Partial bytes are left aligned.
    /// \param[out] _data The allocated copy of GetData()
    /// \return The length in bits of the stream.
    BitSize_t CopyData( unsigned char** _data ) const;

    /// \internal
    /// Set the stream to some initial data.
    void SetData( unsigned char* inByteArray );

    /// Gets the data that BitStream is writing to / reading from.
    /// Partial bytes are left aligned.
    /// \return A pointer to the internal state
    inline unsigned char* GetData( void ) const { return data; }

    /// \brief Write numberToWrite bits from the input source.
    /// \details Right aligned data means in the case of a partial byte, the bits are aligned
    /// from the right (bit 0) rather than the left (as in the normal
    /// internal representation) You would set this to true when
    /// writing user data, and false when copying bitstream data, such
    /// as writing one bitstream to another.
    /// \param[in] inByteArray The data
    /// \param[in] numberOfBitsToWrite The number of bits to write
    /// \param[in] rightAlignedBits if true data will be right aligned
    void WriteBits( const unsigned char* inByteArray, BitSize_t numberOfBitsToWrite, const bool rightAlignedBits = true );

    /// \brief Align the bitstream to the byte boundary and then write the
    /// specified number of bits.
    /// \details This is faster than WriteBits but
    /// wastes the bits to do the alignment and requires you to call
    /// ReadAlignedBits at the corresponding read position.
    /// \param[in] inByteArray The data
    /// \param[in] numberOfBytesToWrite The size of input.
    void WriteAlignedBytes( const unsigned char* inByteArray, const unsigned int numberOfBytesToWrite );

    // Endian swap bytes already in the bitstream
    void EndianSwapBytes( int byteOffset, int length );

    /// \brief Aligns the bitstream, writes inputLength, and writes input. Won't write beyond maxBytesToWrite
    /// \param[in] inByteArray The data
    /// \param[in] inputLength The size of input.
    /// \param[in] maxBytesToWrite Max bytes to write
    void WriteAlignedBytesSafe( const char* inByteArray, const unsigned int inputLength, const unsigned int maxBytesToWrite );

    /// \brief Read bits, starting at the next aligned bits.
    /// \details Note that the modulus 8 starting offset of the sequence must be the same as
    /// was used with WriteBits. This will be a problem with packet
    /// coalescence unless you byte align the coalesced packets.
    /// \param[in] inOutByteArray The byte array larger than @em numberOfBytesToRead
    /// \param[in] numberOfBytesToRead The number of byte to read from the internal state
    /// \return true if there is enough byte.
    [[nodiscard]] bool ReadAlignedBytes( unsigned char* inOutByteArray, const unsigned int numberOfBytesToRead );

    /// \brief Reads what was written by WriteAlignedBytesSafe.
    /// \param[in] inOutByteArray The data
    /// \param[in] maxBytesToRead Maximum number of bytes to read
    /// \return true on success, false on failure.
    [[nodiscard]] bool ReadAlignedBytesSafe( char* inOutByteArray, int& inputLength, const int maxBytesToRead );
    [[nodiscard]] bool ReadAlignedBytesSafe( char* inOutByteArray, unsigned int& inputLength, const unsigned int maxBytesToRead );

    /// \brief Same as ReadAlignedBytesSafe() but allocates the memory for you using rakMalloc_Ex, rather than assuming it is safe to write to
    /// \param[in,out] outByteArray Freed with rakFree_Ex on entry if it is not a pointer to 0. On success, the bytes read, for you
    /// to free with rakFree_Ex, or 0 if there were none. On failure, 0: there is nothing to free.
    /// \param[out] inputLength The number of bytes read, 0 on failure
    /// \param[in] maxBytesToRead Maximum number of bytes to read
    /// \return true on success, false on failure, including when the stream holds fewer bytes than its length claims.
    [[nodiscard]] bool ReadAlignedBytesSafeAlloc( char** outByteArray, int& inputLength, const unsigned int maxBytesToRead );
    [[nodiscard]] bool ReadAlignedBytesSafeAlloc( char** outByteArray, unsigned int& inputLength, const unsigned int maxBytesToRead );

    /// \brief Align the next write and/or read to a byte boundary.
    /// \details This can be used to 'waste' bits to byte align for efficiency reasons It
    /// can also be used to force coalesced bitstreams to start on byte
    /// boundaries so so WriteAlignedBits and ReadAlignedBits both
    /// calculate the same offset when aligning.
    inline void AlignWriteToByteBoundary( void ) { numberOfBitsUsed += 8 - ( ( ( numberOfBitsUsed - 1 ) & 7 ) + 1 ); }

    /// \brief Align the next write and/or read to a byte boundary.
    /// \details This can be used to 'waste' bits to byte align for efficiency reasons It
    /// can also be used to force coalesced bitstreams to start on byte
    /// boundaries so so WriteAlignedBits and ReadAlignedBits both
    /// calculate the same offset when aligning.
    inline void AlignReadToByteBoundary( void ) { readOffset += 8 - ( ( ( readOffset - 1 ) & 7 ) + 1 ); }

    /// \brief Read \a numberOfBitsToRead bits to the output source.
    /// \details alignBitsToRight should be set to true to convert internal
    /// bitstream data to userdata. It should be false if you used
    /// WriteBits with rightAlignedBits false
    /// \param[in] inOutByteArray The resulting bits array
    /// \param[in] numberOfBitsToRead The number of bits to read
    /// \param[in] alignBitsToRight if true bits will be right aligned.
    /// \return true if there is enough bits to read
    [[nodiscard]] bool ReadBits( unsigned char* inOutByteArray, BitSize_t numberOfBitsToRead, const bool alignBitsToRight = true );

    /// \brief Write a 0
    void Write0( void );

    /// \brief Write a 1
    void Write1( void );

    /// \brief Reads 1 bit and returns true if that bit is 1 and false if it is 0.
    [[nodiscard]] bool ReadBit( void );

    /// \brief If we used the constructor version with copy data off, this
    /// *makes sure it is set to on and the data pointed to is copied.
    void AssertCopyData( void );

    /// \brief Use this if you pass a pointer copy to the constructor
    /// *(_copyData==false) and want to overallocate to prevent
    /// reallocation.
    void SetNumberOfBitsAllocated( const BitSize_t lengthInBits );

    /// \brief Reallocates (if necessary) in preparation of writing numberOfBitsToWrite
    void AddBitsAndReallocate( const BitSize_t numberOfBitsToWrite );

    /// \internal
    /// \return How many bits have been allocated internally
    BitSize_t GetNumberOfBitsAllocated( void ) const;

    /// Write zeros until the bitstream is filled up to \a bytes
    void PadWithZeroToByteLength( unsigned int bytes );

    /// Get the number of leading zeros for a number
    /// \param[in] x Number to test
    static int NumberOfLeadingZeroes( uint8_t x );
    static int NumberOfLeadingZeroes( uint16_t x );
    static int NumberOfLeadingZeroes( uint32_t x );
    static int NumberOfLeadingZeroes( uint64_t x );
    static int NumberOfLeadingZeroes( int8_t x );
    static int NumberOfLeadingZeroes( int16_t x );
    static int NumberOfLeadingZeroes( int32_t x );
    static int NumberOfLeadingZeroes( int64_t x );

    /// \internal Unrolled inner loop, for when performance is critical
    void WriteAlignedVar8( const char* inByteArray );
    /// \internal Unrolled inner loop, for when performance is critical
    [[nodiscard]] bool ReadAlignedVar8( char* inOutByteArray );
    /// \internal Unrolled inner loop, for when performance is critical
    void WriteAlignedVar16( const char* inByteArray );
    /// \internal Unrolled inner loop, for when performance is critical
    [[nodiscard]] bool ReadAlignedVar16( char* inOutByteArray );
    /// \internal Unrolled inner loop, for when performance is critical
    void WriteAlignedVar32( const char* inByteArray );
    /// \internal Unrolled inner loop, for when performance is critical
    [[nodiscard]] bool ReadAlignedVar32( char* inOutByteArray );

    inline static bool DoEndianSwap( void )
    {
#ifndef __BITSTREAM_NATIVE_END
        return IsNetworkOrder() == false;
#else
        return false;
#endif
    }
    inline static bool IsBigEndian( void )
    {
        return IsNetworkOrder();
    }
    inline static bool IsNetworkOrder( void )
    {
        bool r = IsNetworkOrderInternal();
        return r;
    }
    // Not inline, won't compile on PC due to winsock include errors
    static bool IsNetworkOrderInternal( void );
    static void ReverseBytes( unsigned char* inByteArray, unsigned char* inOutByteArray, const unsigned int length );
    static void ReverseBytesInPlace( unsigned char* inOutData, const unsigned int length );

private:
    /// The types WriteCompressed() and ReadCompressed() encode exactly as Write() and Read() do.
    template<class templateType>
    static constexpr bool COMPRESSES_AS_WRITTEN = std::is_same_v<templateType, bool> || std::is_same_v<templateType, SystemAddress> || std::is_same_v<templateType, uint24_t> || std::is_same_v<templateType, RakNetGUID>;

    BitStream( const BitStream& invalid )
    {
        (void)invalid;
        RakAssert( 0 );
    }

    BitStream& operator=( const BitStream& invalid )
    {
        (void)invalid;
        RakAssert( 0 );
        static BitStream i;
        return i;
    }

    /// \brief Assume the input source points to a native type, compress and write it.
    void WriteCompressed( const unsigned char* inByteArray, const unsigned int size, const bool unsignedData );

    /// \brief Assume the input source points to a compressed native type. Decompress and read it.
    [[nodiscard]] bool ReadCompressed( unsigned char* inOutByteArray, const unsigned int size, const bool unsignedData );

    void Serialize( const std::string& str );
    [[nodiscard]] bool Deserialize( std::string& str );

    void SerializeCompressed( const std::string& str );
    [[nodiscard]] bool DeserializeCompressed( std::string& str );

    BitSize_t numberOfBitsUsed;
    BitSize_t numberOfBitsAllocated;
    BitSize_t readOffset;

    unsigned char* data;

    /// true if the internal buffer is copy of the data passed to the constructor
    bool copyData;

    /// BitStreams that use less than BITSTREAM_STACK_ALLOCATION_SIZE use the stack, rather than the heap to store data.  It switches over if BITSTREAM_STACK_ALLOCATION_SIZE is exceeded
    unsigned char stackData[BITSTREAM_STACK_ALLOCATION_SIZE];
};

template<class templateType>
inline bool BitStream::Serialize( bool writeToBitstream, templateType& inOutTemplateVar )
{
    if( writeToBitstream )
        Write( inOutTemplateVar );
    else
        return Read( inOutTemplateVar );
    return true;
}

template<class templateType>
inline bool BitStream::SerializeDelta( bool writeToBitstream, templateType& inOutCurrentValue, const templateType& lastValue )
{
    if( writeToBitstream )
        WriteDelta( inOutCurrentValue, lastValue );
    else
        return ReadDelta( inOutCurrentValue );
    return true;
}

template<class templateType>
inline bool BitStream::SerializeDelta( bool writeToBitstream, templateType& inOutCurrentValue )
{
    if( writeToBitstream )
        WriteDelta( inOutCurrentValue );
    else
        return ReadDelta( inOutCurrentValue );
    return true;
}

template<class templateType>
inline bool BitStream::SerializeCompressed( bool writeToBitstream, templateType& inOutTemplateVar )
{
    if( writeToBitstream )
        WriteCompressed( inOutTemplateVar );
    else
        return ReadCompressed( inOutTemplateVar );
    return true;
}

template<class templateType>
inline bool BitStream::SerializeCompressedDelta( bool writeToBitstream, templateType& inOutCurrentValue, const templateType& lastValue )
{
    if( writeToBitstream )
        WriteCompressedDelta( inOutCurrentValue, lastValue );
    else
        return ReadCompressedDelta( inOutCurrentValue );
    return true;
}
//Stoppedhere
template<class templateType>
inline bool BitStream::SerializeCompressedDelta( bool writeToBitstream, templateType& inOutCurrentValue )
{
    if( writeToBitstream )
        WriteCompressedDelta( inOutCurrentValue );
    else
        return ReadCompressedDelta( inOutCurrentValue );
    return true;
}

inline bool BitStream::Serialize( bool writeToBitstream, char* inOutByteArray, const unsigned int numberOfBytes )
{
    if( writeToBitstream )
        Write( inOutByteArray, numberOfBytes );
    else
        return Read( inOutByteArray, numberOfBytes );
    return true;
}

template<class serializationType, class sourceType>
bool BitStream::SerializeCasted( bool writeToBitstream, sourceType& value )
{
    if( writeToBitstream )
        WriteCasted<serializationType>( value );
    else
        return ReadCasted<serializationType>( value );
    return true;
}

template<class templateType>
bool BitStream::SerializeBitsFromIntegerRange( bool writeToBitstream, templateType& value, const templateType minimum, const templateType maximum, bool allowOutsideRange )
{
    int requiredBits = BytesToBits( sizeof( templateType ) ) - NumberOfLeadingZeroes( templateType( maximum - minimum ) );
    return SerializeBitsFromIntegerRange( writeToBitstream, value, minimum, maximum, requiredBits, allowOutsideRange );
}
template<class templateType>
bool BitStream::SerializeBitsFromIntegerRange( bool writeToBitstream, templateType& value, const templateType minimum, const templateType maximum, const int requiredBits, bool allowOutsideRange )
{
    if( writeToBitstream )
        WriteBitsFromIntegerRange( value, minimum, maximum, requiredBits, allowOutsideRange );
    else
        return ReadBitsFromIntegerRange( value, minimum, maximum, requiredBits, allowOutsideRange );
    return true;
}

template<class templateType>
inline bool BitStream::SerializeNormVector( bool writeToBitstream, templateType& x, templateType& y, templateType& z )
{
    if( writeToBitstream )
        WriteNormVector( x, y, z );
    else
        return ReadNormVector( x, y, z );
    return true;
}

template<class templateType>
inline bool BitStream::SerializeVector( bool writeToBitstream, templateType& x, templateType& y, templateType& z )
{
    if( writeToBitstream )
        WriteVector( x, y, z );
    else
        return ReadVector( x, y, z );
    return true;
}

template<class templateType>
inline bool BitStream::SerializeNormQuat( bool writeToBitstream, templateType& w, templateType& x, templateType& y, templateType& z )
{
    if( writeToBitstream )
        WriteNormQuat( w, x, y, z );
    else
        return ReadNormQuat( w, x, y, z );
    return true;
}

template<class templateType>
inline bool BitStream::SerializeOrthMatrix(
    bool writeToBitstream,
    templateType& m00, templateType& m01, templateType& m02,
    templateType& m10, templateType& m11, templateType& m12,
    templateType& m20, templateType& m21, templateType& m22 )
{
    if( writeToBitstream )
        WriteOrthMatrix( m00, m01, m02, m10, m11, m12, m20, m21, m22 );
    else
        return ReadOrthMatrix( m00, m01, m02, m10, m11, m12, m20, m21, m22 );
    return true;
}

inline bool BitStream::SerializeBits( bool writeToBitstream, unsigned char* inOutByteArray, const BitSize_t numberOfBitsToSerialize, const bool rightAlignedBits )
{
    if( writeToBitstream )
        WriteBits( inOutByteArray, numberOfBitsToSerialize, rightAlignedBits );
    else
        return ReadBits( inOutByteArray, numberOfBitsToSerialize, rightAlignedBits );
    return true;
}

template<class templateType>
inline void BitStream::Write( const templateType& inTemplateVar )
{
    if constexpr( std::is_same_v<templateType, bool> )
    {
        if( inTemplateVar )
            Write1();
        else
            Write0();
    }
    else if constexpr( std::is_same_v<templateType, SystemAddress> )
    {
        Write( inTemplateVar.GetIPVersion() );
        if( inTemplateVar.GetIPVersion() == 4 )
        {
            // Hide the address so routers don't modify it
            SystemAddress var2 = inTemplateVar;
            uint32_t binaryAddress = ~inTemplateVar.address.addr4.sin_addr.s_addr;
            // Don't endian swap the address or port
            WriteBits( (unsigned char*)&binaryAddress, sizeof( binaryAddress ) * 8, true );
            unsigned short p = var2.GetPortNetworkOrder();
            WriteBits( (unsigned char*)&p, sizeof( unsigned short ) * 8, true );
        }
        else
        {
#if RAKNET_SUPPORT_IPV6 == 1
            // Don't endian swap
            WriteBits( (const unsigned char*)&inTemplateVar.address.addr6, sizeof( inTemplateVar.address.addr6 ) * 8, true );
#endif
        }
    }
    else if constexpr( std::is_same_v<templateType, uint24_t> )
    {
        AlignWriteToByteBoundary();
        AddBitsAndReallocate( 3 * 8 );

        if( IsBigEndian() == false )
        {
            data[( numberOfBitsUsed >> 3 ) + 0] = ( (unsigned char*)&inTemplateVar.val )[0];
            data[( numberOfBitsUsed >> 3 ) + 1] = ( (unsigned char*)&inTemplateVar.val )[1];
            data[( numberOfBitsUsed >> 3 ) + 2] = ( (unsigned char*)&inTemplateVar.val )[2];
        }
        else
        {
            data[( numberOfBitsUsed >> 3 ) + 0] = ( (unsigned char*)&inTemplateVar.val )[3];
            data[( numberOfBitsUsed >> 3 ) + 1] = ( (unsigned char*)&inTemplateVar.val )[2];
            data[( numberOfBitsUsed >> 3 ) + 2] = ( (unsigned char*)&inTemplateVar.val )[1];
        }

        numberOfBitsUsed += 3 * 8;
    }
    else if constexpr( std::is_same_v<templateType, RakNetGUID> )
        Write( inTemplateVar.g );
    else if constexpr( std::is_same_v<templateType, std::string> )
        Serialize( inTemplateVar );
    else if constexpr( sizeof( templateType ) == 1 )
        WriteBits( (unsigned char*)&inTemplateVar, sizeof( templateType ) * 8, true );
    else
    {
#ifndef __BITSTREAM_NATIVE_END
        if( DoEndianSwap() )
        {
            unsigned char output[sizeof( templateType )];
            ReverseBytes( (unsigned char*)&inTemplateVar, output, sizeof( templateType ) );
            WriteBits( (unsigned char*)output, sizeof( templateType ) * 8, true );
        }
        else
#endif
            WriteBits( (unsigned char*)&inTemplateVar, sizeof( templateType ) * 8, true );
    }
}

template<class templateType>
inline void BitStream::WritePtr( templateType* inTemplateVar )
{
    if constexpr( sizeof( templateType ) == 1 )
        WriteBits( (unsigned char*)inTemplateVar, sizeof( templateType ) * 8, true );
    else
    {
#ifndef __BITSTREAM_NATIVE_END
        if( DoEndianSwap() )
        {
            unsigned char output[sizeof( templateType )];
            ReverseBytes( (unsigned char*)inTemplateVar, output, sizeof( templateType ) );
            WriteBits( (unsigned char*)output, sizeof( templateType ) * 8, true );
        }
        else
#endif
            WriteBits( (unsigned char*)inTemplateVar, sizeof( templateType ) * 8, true );
    }
}

/// \brief Write any integral type to a bitstream.
/// \details If the current value is different from the last value
/// the current value will be written.  Otherwise, a single bit will be written
/// \param[in] currentValue The current value to write
/// \param[in] lastValue The last value to compare against
template<class templateType>
inline void BitStream::WriteDelta( const templateType& currentValue, const templateType& lastValue )
{
    if constexpr( std::is_same_v<templateType, bool> )
    {
        (void)lastValue;

        Write( currentValue );
    }
    else if( currentValue == lastValue )
    {
        Write( false );
    }
    else
    {
        Write( true );
        Write( currentValue );
    }
}

/// \brief WriteDelta when you don't know what the last value is, or there is no last value.
/// \param[in] currentValue The current value to write
template<class templateType>
inline void BitStream::WriteDelta( const templateType& currentValue )
{
    Write( true );
    Write( currentValue );
}

/// \brief Write any integral type to a bitstream.
/// \details Undefine __BITSTREAM_NATIVE_END if you need endian swapping.
/// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
/// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
/// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
/// \param[in] inTemplateVar The value to write
template<class templateType>
inline void BitStream::WriteCompressed( const templateType& inTemplateVar )
{
    if constexpr( COMPRESSES_AS_WRITTEN<templateType> )
        Write( inTemplateVar );
    else if constexpr( std::is_same_v<templateType, float> )
    {
        RakAssert( inTemplateVar > -1.01f && inTemplateVar < 1.01f );
        const float varCopy = std::clamp( inTemplateVar, -1.0f, 1.0f );
        Write( (unsigned short)( ( varCopy + 1.0f ) * 32767.5f ) );
    }
    else if constexpr( std::is_same_v<templateType, double> )
    {
        RakAssert( inTemplateVar > -1.01 && inTemplateVar < 1.01 );
        const double varCopy = std::clamp( inTemplateVar, -1.0, 1.0 );
        Write( (uint32_t)( ( varCopy + 1.0 ) * 2147483648.0 ) );
    }
    else if constexpr( std::is_same_v<templateType, std::string> )
        SerializeCompressed( inTemplateVar );
    else if constexpr( sizeof( templateType ) == 1 )
        WriteCompressed( (unsigned char*)&inTemplateVar, sizeof( templateType ) * 8, true );
    else
    {
#ifndef __BITSTREAM_NATIVE_END
        if( DoEndianSwap() )
        {
            unsigned char output[sizeof( templateType )];
            ReverseBytes( (unsigned char*)&inTemplateVar, output, sizeof( templateType ) );
            WriteCompressed( (unsigned char*)output, sizeof( templateType ) * 8, true );
        }
        else
#endif
            WriteCompressed( (unsigned char*)&inTemplateVar, sizeof( templateType ) * 8, true );
    }
}

/// \brief Write any integral type to a bitstream.
/// \details If the current value is different from the last value
/// the current value will be written.  Otherwise, a single bit will be written
/// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
/// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
/// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
/// \param[in] currentValue The current value to write
/// \param[in] lastValue The last value to compare against
template<class templateType>
inline void BitStream::WriteCompressedDelta( const templateType& currentValue, const templateType& lastValue )
{
    if constexpr( std::is_same_v<templateType, bool> )
    {
        (void)lastValue;

        Write( currentValue );
    }
    else if( currentValue == lastValue )
    {
        Write( false );
    }
    else
    {
        Write( true );
        WriteCompressed( currentValue );
    }
}

/// \brief Save as WriteCompressedDelta(const templateType &currentValue, const templateType &lastValue)
/// when we have an unknown second parameter
template<class templateType>
inline void BitStream::WriteCompressedDelta( const templateType& currentValue )
{
    if constexpr( std::is_same_v<templateType, bool> )
        Write( currentValue );
    else
    {
        Write( true );
        WriteCompressed( currentValue );
    }
}

/// \brief Read any integral type from a bitstream.  Define __BITSTREAM_NATIVE_END if you need endian swapping.
/// \param[in] outTemplateVar The value to read
template<class templateType>
inline bool BitStream::Read( templateType& outTemplateVar )
{
    if constexpr( std::is_same_v<templateType, bool> )
    {
        if( readOffset + 1 > numberOfBitsUsed )
            return false;

        if( data[readOffset >> 3] & ( 0x80 >> ( readOffset & 7 ) ) ) // Is it faster to just write it out here?
            outTemplateVar = true;
        else
            outTemplateVar = false;

        // Has to be on a different line for Mac
        readOffset++;

        return true;
    }
    else if constexpr( std::is_same_v<templateType, SystemAddress> )
    {
        unsigned char ipVersion;
        if( !Read( ipVersion ) )
            return false;
        if( ipVersion == 4 )
        {
            outTemplateVar.address.addr4.sin_family = AF_INET;
            // Read(var.binaryAddress);
            // Don't endian swap the address or port
            uint32_t binaryAddress;
            if( !ReadBits( (unsigned char*)&binaryAddress, sizeof( binaryAddress ) * 8, true ) )
                return false;
            // Unhide the IP address, done to prevent routers from changing it
            outTemplateVar.address.addr4.sin_addr.s_addr = ~binaryAddress;
            bool b = ReadBits( (unsigned char*)&outTemplateVar.address.addr4.sin_port, sizeof( outTemplateVar.address.addr4.sin_port ) * 8, true );
            outTemplateVar.debugPort = ntohs( outTemplateVar.address.addr4.sin_port );
            return b;
        }
        else
        {
#if RAKNET_SUPPORT_IPV6 == 1
            bool b = ReadBits( (unsigned char*)&outTemplateVar.address.addr6, sizeof( outTemplateVar.address.addr6 ) * 8, true );
            outTemplateVar.debugPort = ntohs( outTemplateVar.address.addr6.sin6_port );
            return b;
#else
            return false;
#endif
        }
    }
    else if constexpr( std::is_same_v<templateType, uint24_t> )
    {
        AlignReadToByteBoundary();
        if( readOffset + 3 * 8 > numberOfBitsUsed )
            return false;

        if( IsBigEndian() == false )
        {
            ( (unsigned char*)&outTemplateVar.val )[0] = data[( readOffset >> 3 ) + 0];
            ( (unsigned char*)&outTemplateVar.val )[1] = data[( readOffset >> 3 ) + 1];
            ( (unsigned char*)&outTemplateVar.val )[2] = data[( readOffset >> 3 ) + 2];
            ( (unsigned char*)&outTemplateVar.val )[3] = 0;
        }
        else
        {

            ( (unsigned char*)&outTemplateVar.val )[3] = data[( readOffset >> 3 ) + 0];
            ( (unsigned char*)&outTemplateVar.val )[2] = data[( readOffset >> 3 ) + 1];
            ( (unsigned char*)&outTemplateVar.val )[1] = data[( readOffset >> 3 ) + 2];
            ( (unsigned char*)&outTemplateVar.val )[0] = 0;
        }

        readOffset += 3 * 8;
        return true;
    }
    else if constexpr( std::is_same_v<templateType, RakNetGUID> )
        return Read( outTemplateVar.g );
    else if constexpr( std::is_same_v<templateType, std::string> )
        return Deserialize( outTemplateVar );
    else if constexpr( sizeof( templateType ) == 1 )
        return ReadBits( (unsigned char*)&outTemplateVar, sizeof( templateType ) * 8, true );
    else
    {
#ifndef __BITSTREAM_NATIVE_END
        if( DoEndianSwap() )
        {
            unsigned char output[sizeof( templateType )];
            if( ReadBits( (unsigned char*)output, sizeof( templateType ) * 8, true ) )
            {
                ReverseBytes( output, (unsigned char*)&outTemplateVar, sizeof( templateType ) );
                return true;
            }
            return false;
        }
        else
#endif
            return ReadBits( (unsigned char*)&outTemplateVar, sizeof( templateType ) * 8, true );
    }
}

/// \brief Read any integral type from a bitstream.
/// \details If the written value differed from the value compared against in the write function,
/// var will be updated.  Otherwise it will retain the current value.
/// ReadDelta is only valid from a previous call to WriteDelta
/// \param[in] outTemplateVar The value to read
template<class templateType>
inline bool BitStream::ReadDelta( templateType& outTemplateVar )
{
    if constexpr( std::is_same_v<templateType, bool> )
        return Read( outTemplateVar );
    else
    {
        bool dataWritten;
        bool success;
        success = Read( dataWritten );
        if( dataWritten )
            success = Read( outTemplateVar );
        return success;
    }
}

/// \brief Read any integral type from a bitstream.
/// \details Undefine __BITSTREAM_NATIVE_END if you need endian swapping.
/// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
/// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
/// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
/// \param[in] outTemplateVar The value to read
template<class templateType>
inline bool BitStream::ReadCompressed( templateType& outTemplateVar )
{
    if constexpr( COMPRESSES_AS_WRITTEN<templateType> )
        return Read( outTemplateVar );
    else if constexpr( std::is_same_v<templateType, float> )
    {
        unsigned short compressedFloat;
        if( Read( compressedFloat ) )
        {
            outTemplateVar = ( (float)compressedFloat / 32767.5f - 1.0f );
            return true;
        }
        return false;
    }
    else if constexpr( std::is_same_v<templateType, double> )
    {
        uint32_t compressedFloat;
        if( Read( compressedFloat ) )
        {
            outTemplateVar = ( (double)compressedFloat / 2147483648.0 - 1.0 );
            return true;
        }
        return false;
    }
    else if constexpr( std::is_same_v<templateType, std::string> )
        return DeserializeCompressed( outTemplateVar );
    else if constexpr( sizeof( templateType ) == 1 )
        return ReadCompressed( (unsigned char*)&outTemplateVar, sizeof( templateType ) * 8, true );
    else
    {
#ifndef __BITSTREAM_NATIVE_END
        if( DoEndianSwap() )
        {
            unsigned char output[sizeof( templateType )];
            if( ReadCompressed( (unsigned char*)output, sizeof( templateType ) * 8, true ) )
            {
                ReverseBytes( output, (unsigned char*)&outTemplateVar, sizeof( templateType ) );
                return true;
            }
            return false;
        }
        else
#endif
            return ReadCompressed( (unsigned char*)&outTemplateVar, sizeof( templateType ) * 8, true );
    }
}

/// \brief Read any integral type from a bitstream.
/// \details If the written value differed from the value compared against in the write function,
/// var will be updated.  Otherwise it will retain the current value.
/// the current value will be updated.
/// For floating point, this is lossy, using 2 bytes for a float and 4 for a double.  The range must be between -1 and +1.
/// For non-floating point, this is lossless, but only has benefit if you use less than half the bits of the type
/// If you are not using __BITSTREAM_NATIVE_END the opposite is true for types larger than 1 byte
/// ReadCompressedDelta is only valid from a previous call to WriteDelta
/// \param[in] outTemplateVar The value to read
template<class templateType>
inline bool BitStream::ReadCompressedDelta( templateType& outTemplateVar )
{
    if constexpr( std::is_same_v<templateType, bool> )
        return Read( outTemplateVar );
    else
    {
        bool dataWritten;
        bool success;
        success = Read( dataWritten );
        if( dataWritten )
            success = ReadCompressed( outTemplateVar );
        return success;
    }
}

template<class destinationType, class sourceType>
void BitStream::WriteCasted( const sourceType& value )
{
    destinationType val = (destinationType)value;
    Write( val );
}

template<class templateType>
void BitStream::WriteBitsFromIntegerRange( const templateType value, const templateType minimum, const templateType maximum, bool allowOutsideRange )
{
    int requiredBits = BytesToBits( sizeof( templateType ) ) - NumberOfLeadingZeroes( templateType( maximum - minimum ) );
    WriteBitsFromIntegerRange( value, minimum, maximum, requiredBits, allowOutsideRange );
}
template<class templateType>
void BitStream::WriteBitsFromIntegerRange( const templateType value, const templateType minimum, const templateType maximum, const int requiredBits, bool allowOutsideRange )
{
    RakAssert( maximum >= minimum );
    RakAssert( allowOutsideRange == true || ( value >= minimum && value <= maximum ) );
    if( allowOutsideRange )
    {
        if( value < minimum || value > maximum )
        {
            Write( true );
            Write( value );
            return;
        }
        Write( false );
    }
    templateType valueOffMin = value - minimum;
    if( IsBigEndian() == true )
    {
        unsigned char output[sizeof( templateType )];
        ReverseBytes( (unsigned char*)&valueOffMin, output, sizeof( templateType ) );
        WriteBits( output, requiredBits );
    }
    else
    {
        WriteBits( (unsigned char*)&valueOffMin, requiredBits );
    }
}

template<class templateType> // templateType for this function must be a float or double
void BitStream::WriteNormVector( templateType x, templateType y, templateType z )
{
    RakAssert( x <= 1.01 && y <= 1.01 && z <= 1.01 && x >= -1.01 && y >= -1.01 && z >= -1.01 );

    WriteFloat16( (float)x, -1.0f, 1.0f );
    WriteFloat16( (float)y, -1.0f, 1.0f );
    WriteFloat16( (float)z, -1.0f, 1.0f );
}

template<class templateType> // templateType for this function must be a float or double
void BitStream::WriteVector( templateType x, templateType y, templateType z )
{
    templateType magnitude = sqrt( x * x + y * y + z * z );
    Write( (float)magnitude );
    if( magnitude > 0.00001f )
    {
        WriteCompressed( (float)( x / magnitude ) );
        WriteCompressed( (float)( y / magnitude ) );
        WriteCompressed( (float)( z / magnitude ) );
        //  Write((unsigned short)((x/magnitude+1.0f)*32767.5f));
        //  Write((unsigned short)((y/magnitude+1.0f)*32767.5f));
        //  Write((unsigned short)((z/magnitude+1.0f)*32767.5f));
    }
}

template<class templateType> // templateType for this function must be a float or double
void BitStream::WriteNormQuat( templateType w, templateType x, templateType y, templateType z )
{
    Write( (bool)( w < 0.0 ) );
    Write( (bool)( x < 0.0 ) );
    Write( (bool)( y < 0.0 ) );
    Write( (bool)( z < 0.0 ) );
    Write( (unsigned short)( fabs( x ) * 65535.0 ) );
    Write( (unsigned short)( fabs( y ) * 65535.0 ) );
    Write( (unsigned short)( fabs( z ) * 65535.0 ) );
    // Leave out w and calculate it on the target
}

template<class templateType> // templateType for this function must be a float or double
void BitStream::WriteOrthMatrix(
    templateType m00, templateType m01, templateType m02,
    templateType m10, templateType m11, templateType m12,
    templateType m20, templateType m21, templateType m22 )
{
    double qw;
    double qx;
    double qy;
    double qz;

    // Convert matrix to quat
    // http://www.euclideanspace.com/maths/geometry/rotations/conversions/matrixToQuaternion/
    float sum;
    sum = 1 + m00 + m11 + m22;
    sum = std::max<float>( sum, 0.0f );
    qw = sqrt( sum ) / 2;
    sum = 1 + m00 - m11 - m22;
    sum = std::max<float>( sum, 0.0f );
    qx = sqrt( sum ) / 2;
    sum = 1 - m00 + m11 - m22;
    sum = std::max<float>( sum, 0.0f );
    qy = sqrt( sum ) / 2;
    sum = 1 - m00 - m11 + m22;
    sum = std::max<float>( sum, 0.0f );
    qz = sqrt( sum ) / 2;
    if( qw < 0.0 )
        qw = 0.0;
    if( qx < 0.0 )
        qx = 0.0;
    if( qy < 0.0 )
        qy = 0.0;
    if( qz < 0.0 )
        qz = 0.0;
    qx = std::copysign( qx, (double)( m21 - m12 ) );
    qy = std::copysign( qy, (double)( m02 - m20 ) );
    qz = std::copysign( qz, (double)( m10 - m01 ) );

    WriteNormQuat( qw, qx, qy, qz );
}

template<class serializationType, class sourceType>
bool BitStream::ReadCasted( sourceType& value )
{
    serializationType val;
    bool success = Read( val );
    value = (sourceType)val;
    return success;
}

template<class templateType>
bool BitStream::ReadBitsFromIntegerRange( templateType& value, const templateType minimum, const templateType maximum, bool allowOutsideRange )
{
    int requiredBits = BytesToBits( sizeof( templateType ) ) - NumberOfLeadingZeroes( templateType( maximum - minimum ) );
    return ReadBitsFromIntegerRange( value, minimum, maximum, requiredBits, allowOutsideRange );
}
template<class templateType>
bool BitStream::ReadBitsFromIntegerRange( templateType& value, const templateType minimum, const templateType maximum, const int requiredBits, bool allowOutsideRange )
{
    RakAssert( maximum >= minimum );
    if( allowOutsideRange )
    {
        bool isOutsideRange;
        Read( isOutsideRange );
        if( isOutsideRange )
            return Read( value );
    }
    unsigned char output[sizeof( templateType )];
    memset( output, 0, sizeof( output ) );
    bool success = ReadBits( output, requiredBits );
    if( success )
    {
        if( IsBigEndian() == true )
            ReverseBytesInPlace( output, sizeof( output ) );
        memcpy( &value, output, sizeof( output ) );

        value += minimum;
    }

    return success;
}

template<class templateType> // templateType for this function must be a float or double
bool BitStream::ReadNormVector( templateType& x, templateType& y, templateType& z )
{
    float xIn, yIn, zIn;
    ReadFloat16( xIn, -1.0f, 1.0f );
    ReadFloat16( yIn, -1.0f, 1.0f );
    ReadFloat16( zIn, -1.0f, 1.0f );
    x = xIn;
    y = yIn;
    z = zIn;
    return true;
}

template<class templateType> // templateType for this function must be a float or double
bool BitStream::ReadVector( templateType& x, templateType& y, templateType& z )
{
    float magnitude;
    //unsigned short sx,sy,sz;
    if( !Read( magnitude ) )
        return false;
    if( magnitude > 0.00001f )
    {
        //  Read(sx);
        //  Read(sy);
        //  if (!Read(sz))
        //      return false;
        //  x=((float)sx / 32767.5f - 1.0f) * magnitude;
        //  y=((float)sy / 32767.5f - 1.0f) * magnitude;
        //  z=((float)sz / 32767.5f - 1.0f) * magnitude;
        float cx = 0.0f, cy = 0.0f, cz = 0.0f;
        ReadCompressed( cx );
        ReadCompressed( cy );
        if( !ReadCompressed( cz ) )
            return false;
        x = cx;
        y = cy;
        z = cz;
        x *= magnitude;
        y *= magnitude;
        z *= magnitude;
    }
    else
    {
        x = 0.0;
        y = 0.0;
        z = 0.0;
    }
    return true;
}

template<class templateType> // templateType for this function must be a float or double
bool BitStream::ReadNormQuat( templateType& w, templateType& x, templateType& y, templateType& z )
{
    bool cwNeg = false, cxNeg = false, cyNeg = false, czNeg = false;
    unsigned short cx, cy, cz;
    Read( cwNeg );
    Read( cxNeg );
    Read( cyNeg );
    Read( czNeg );
    Read( cx );
    Read( cy );
    if( !Read( cz ) )
        return false;

    // Calculate w from x,y,z
    x = (templateType)( cx / 65535.0 );
    y = (templateType)( cy / 65535.0 );
    z = (templateType)( cz / 65535.0 );
    if( cxNeg )
        x = -x;
    if( cyNeg )
        y = -y;
    if( czNeg )
        z = -z;
    float difference = 1.0f - x * x - y * y - z * z;
    if( difference < 0.0f )
        difference = 0.0f;
    w = (templateType)( sqrt( difference ) );
    if( cwNeg )
        w = -w;

    return true;
}

template<class templateType> // templateType for this function must be a float or double
bool BitStream::ReadOrthMatrix(
    templateType& m00, templateType& m01, templateType& m02,
    templateType& m10, templateType& m11, templateType& m12,
    templateType& m20, templateType& m21, templateType& m22 )
{
    float qw, qx, qy, qz;
    if( !ReadNormQuat( qw, qx, qy, qz ) )
        return false;

    // Quat to orthogonal rotation matrix
    // http://www.euclideanspace.com/maths/geometry/rotations/conversions/quaternionToMatrix/index.htm
    double sqw = (double)qw * (double)qw;
    double sqx = (double)qx * (double)qx;
    double sqy = (double)qy * (double)qy;
    double sqz = (double)qz * (double)qz;
    m00 = (templateType)( sqx - sqy - sqz + sqw ); // since sqw + sqx + sqy + sqz =1
    m11 = (templateType)( -sqx + sqy - sqz + sqw );
    m22 = (templateType)( -sqx - sqy + sqz + sqw );

    double tmp1 = (double)qx * (double)qy;
    double tmp2 = (double)qz * (double)qw;
    m10 = (templateType)( 2.0 * ( tmp1 + tmp2 ) );
    m01 = (templateType)( 2.0 * ( tmp1 - tmp2 ) );

    tmp1 = (double)qx * (double)qz;
    tmp2 = (double)qy * (double)qw;
    m20 = (templateType)( 2.0 * ( tmp1 - tmp2 ) );
    m02 = (templateType)( 2.0 * ( tmp1 + tmp2 ) );
    tmp1 = (double)qy * (double)qz;
    tmp2 = (double)qx * (double)qw;
    m21 = (templateType)( 2.0 * ( tmp1 + tmp2 ) );
    m12 = (templateType)( 2.0 * ( tmp1 - tmp2 ) );

    return true;
}

template<class templateType>
BitStream& operator<<( BitStream& out, const templateType& c )
{
    out.Write( c );
    return out;
}
template<class templateType>
BitStream& operator>>( BitStream& in, templateType& c )
{
    bool success = in.Read( c );
    (void)success;

    RakAssert( success );
    return in;
}

} // namespace RakNet
