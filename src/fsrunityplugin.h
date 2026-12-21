#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "IUnityInterface.h"
#include "IUnityLog.h"
#include "IUnityGraphics.h"


class FSRUnityPlugin
{
public:
    enum PassEvent
    {
        INVALID = 0,
        INITIALIZE = 1,
        DISPATCH,
        REACTIVEMASK,
        DESTROY,
        MAX
    };

    // The top byte of DispatchParam::flags and GenReactiveParam::flags, which FSR's own flags leave free, marks the
    // texture fields that hold a Unity render buffer (RenderBuffer.GetNativeRenderBufferPtr) rather than a native
    // texture, one bit per field in the order the struct lists them. Scripts set these bits only when the plugin exports
    // FSRTakesRenderBuffers, and they're cleared before the flags reach FSR.
    enum RenderBufferFlags : uint32_t
    {
        RENDER_BUFFER_COLOR = 1u << 24,
        RENDER_BUFFER_DEPTH = 1u << 25,
        RENDER_BUFFER_MOTION_VECTORS = 1u << 26,
        RENDER_BUFFER_EXPOSURE = 1u << 27,
        RENDER_BUFFER_REACTIVE = 1u << 28,
        RENDER_BUFFER_TRANSPARENCY_AND_COMPOSITION = 1u << 29,
        RENDER_BUFFER_OUTPUT = 1u << 30,
        RENDER_BUFFER_COLOR_OPAQUE_ONLY = 1u << 24,
        RENDER_BUFFER_COLOR_PRE_UPSCALE = 1u << 25,
        RENDER_BUFFER_OUT_REACTIVE = 1u << 26,
        RENDER_BUFFER_ALL = 0xFFu << 24
    };

    // Adds name to missing when a texture a dispatch needs came to nothing: given is what the script passed, and found is
    // the native resource it led to.
    static void CheckTexture(std::string& missing, const char* name, const void* given, const void* found)
    {
        if (found == nullptr) {
            missing += missing.empty() ? "" : ", ";
            missing += name;
            missing += given == nullptr ? " (none given)" : " (Unity found no texture for it)";
        }
    }

    // The event ID Unity reserved for a pass event (see EventBase), or -1.
    static int EventID(PassEvent passEvent)
    {
        return EventBase >= 0 && passEvent > INVALID && passEvent < MAX ? EventBase + passEvent : -1;
    }

    // The pass event an event ID Unity reserved stands for, or INVALID. Until scripts ask for one (FSRGetEventID), every
    // ID is taken as (instance << 16) + pass event, as scripts from before issue them, which can be the same numbers.
    static PassEvent ReservedPassEvent(int eventID)
    {
        if (EventBase < 0 || !EventIDsInUse.load() || eventID <= EventBase || eventID >= EventBase + MAX) {
            return INVALID;
        }
        return static_cast<PassEvent>(eventID - EventBase);
    }

public:
    static IUnityInterfaces* UnityInterfaces;
    static IUnityGraphics* UnityGraphics;
    static IUnityLog* UnityLog;
    // The first of the event IDs Unity reserved for this plugin (IUnityGraphics::ReserveEventIDRange), the pass events'
    // following it in their order; -1 when it reserved none.
    static int EventBase;
    // Whether scripts issue events with the reserved event IDs (they asked for one with FSRGetEventID).
    static std::atomic<bool> EventIDsInUse;
};

#define FSR_LOG(msg) UNITY_LOG(FSRUnityPlugin::UnityLog, msg);
#define FSR_ERROR(msg) UNITY_LOG_ERROR(FSRUnityPlugin::UnityLog, msg);