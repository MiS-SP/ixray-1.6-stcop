# Tracy 0.14.1: ThreadCtxCheckSerial runs before processing the current item.
# Earlier items already released their payloads. Leaving them in m_serialDequeue
# lets ClearSerial free them again on the next on-demand connection.
file(READ "${TRACY_PROFILER_SOURCE}" TracyProfilerContent)
set(TracySerialOriginal [=[case ThreadCtxStatus::ConnectionLost: return DequeueStatus::ConnectionLost;]=])
set(TracySerialFixed [=[case ThreadCtxStatus::ConnectionLost: \
        while( item != end ) FreeAssociatedMemory( *item++ ); \
        m_serialDequeue.clear(); \
        return DequeueStatus::ConnectionLost;]=])

string(FIND "${TracyProfilerContent}" "${TracySerialFixed}" TracySerialPosition)
if(NOT TracySerialPosition EQUAL -1)
    return()
endif()

string(FIND "${TracyProfilerContent}" "${TracySerialOriginal}" TracySerialPosition)
if(TracySerialPosition EQUAL -1)
    message(FATAL_ERROR "Tracy ThreadCtxCheckSerial has changed. Review the disconnect fix.")
endif()

string(REPLACE "${TracySerialOriginal}" "${TracySerialFixed}" TracyProfilerContent "${TracyProfilerContent}")
file(CONFIGURE OUTPUT "${TRACY_PROFILER_SOURCE}" CONTENT "${TracyProfilerContent}" @ONLY NEWLINE_STYLE LF)
