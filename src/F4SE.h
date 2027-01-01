#pragma once
#include <cstddef>
#include <cstdint>

// The small part of the F4SE plugin interface we use, as declared in F4SE 0.7.9 PluginAPI.h.
namespace F4SE
{
    constexpr std::uint32_t kRuntime_1_11_240 = 0x010B0F00;

    struct VersionData
    {
        std::uint32_t dataVersion = 1;
        std::uint32_t pluginVersion;
        char          name[256];
        char          author[256];
        std::uint32_t addressIndependence;
        std::uint32_t structureIndependence;
        std::uint32_t compatibleVersions[16];
        std::uint32_t seVersionRequired;
        std::uint32_t reservedNonBreaking;
        std::uint32_t reservedBreaking;
        std::uint8_t  reserved[512];
    };
    static_assert(offsetof(VersionData, compatibleVersions) == 528);
    static_assert(sizeof(VersionData) == 1116);

    struct Interface
    {
        std::uint32_t f4seVersion;
        std::uint32_t runtimeVersion;
        std::uint32_t editorVersion;
        std::uint32_t isEditor;
        void* (*QueryInterface)(std::uint32_t id);
        std::uint32_t (*GetPluginHandle)();
    };

    constexpr std::uint32_t kInterface_Messaging = 1;

    struct Message
    {
        const char*   sender;
        std::uint32_t type;
        std::uint32_t dataLen;
        void*         data;
    };

    struct Messaging
    {
        std::uint32_t interfaceVersion;
        bool (*RegisterListener)(std::uint32_t listener, const char* sender, void (*handler)(Message*));
        bool (*Dispatch)(std::uint32_t sender, std::uint32_t type, void* data, std::uint32_t dataLen, const char* receiver);
    };

    constexpr const char* kMessageNames[] = {
        "PostLoad", "PostPostLoad", "PreLoadGame", "PostLoadGame", "PreSaveGame", "PostSaveGame",
        "DeleteGame", "InputLoaded", "NewGame", "GameLoaded", "GameDataReady"
    };
    constexpr std::uint32_t kMessage_GameLoaded = 9;
}
