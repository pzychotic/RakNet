#pragma once

#include "RakAssert.h"
#include "RakMemoryOverride.h"

#include <cstddef>

/// Watches rakMalloc_Ex while in scope: records the largest allocation, counts the calls and
/// the notifyOutOfMemory calls, and optionally fails one chosen size.
///
/// SetMalloc_Ex and SetNotifyOutOfMemory are RakNet's own documented hooks, so this drives the
/// real allocator rather than a test-only seam. They are global and this is not thread-safe, so
/// use it only while no RakNet thread runs.
class MallocProbe
{
public:
    /// \a failSize, when non-zero, makes an allocation of exactly that many bytes return null
    /// rather than reach the real allocator. Every other size passes through, so choose one
    /// that nothing else in scope asks for.
    explicit MallocProbe( size_t failSize = 0 )
    {
        RakAssert( s_previousMalloc == nullptr );
        s_largest = 0;
        s_calls = 0;
        s_outOfMemoryNotices = 0;
        s_failSize = failSize;
        s_previousMalloc = RakNet::GetMalloc_Ex();
        s_previousNotify = RakNet::notifyOutOfMemory;
        RakNet::SetMalloc_Ex( &Intercept );
        RakNet::SetNotifyOutOfMemory( &CountOutOfMemory );
    }

    ~MallocProbe()
    {
        RakNet::SetMalloc_Ex( s_previousMalloc );
        RakNet::SetNotifyOutOfMemory( s_previousNotify );
        s_previousMalloc = nullptr;
    }

    MallocProbe( const MallocProbe& ) = delete;
    MallocProbe& operator=( const MallocProbe& ) = delete;

    // These keep the last probe's figures once it is gone.
    static size_t Largest() { return s_largest; }
    static int Calls() { return s_calls; }
    static int OutOfMemoryNotices() { return s_outOfMemoryNotices; }

private:
    static void* Intercept( size_t size, const char* file, unsigned int line )
    {
        ++s_calls;
        if( size > s_largest )
        {
            s_largest = size;
        }
        if( s_failSize != 0 && size == s_failSize )
        {
            return nullptr;
        }
        return s_previousMalloc( size, file, line );
    }

    static void CountOutOfMemory( const char*, const long ) { ++s_outOfMemoryNotices; }

    static inline void* ( *s_previousMalloc )( size_t, const char*, unsigned int ) = nullptr;
    static inline void ( *s_previousNotify )( const char*, const long ) = nullptr;
    static inline size_t s_largest = 0;
    static inline size_t s_failSize = 0;
    static inline int s_calls = 0;
    static inline int s_outOfMemoryNotices = 0;
};
