#pragma once
// Fallout4.exe 1.11.240. Include Addresses.h, not this file.

constexpr std::uint32_t kGameVersion = 0x010B0F00;  // as F4SE writes it

// ---- Globals ----
constexpr std::uint32_t kTES = 0x32DD158;
constexpr std::uint32_t kPlayer = 0x32DD370;
constexpr std::uint32_t kLoadingShown = 0x30E8946;     // set by ShowLoadingMenu, cleared by HideLoadingMenu
constexpr std::uint32_t kQuietLoading = 0x30E8947;     // while set, ShowLoadingMenu opens no menu
constexpr std::uint32_t kNullHandle = 0x30E5280;
constexpr std::uint32_t kUI = 0x30E8930;
constexpr std::uint32_t kUIMessageQueue = 0x30E8B20;
constexpr std::uint32_t kRenderWindow = 0x38E13B0;     // window being drawn to
constexpr std::uint32_t kRendererLock = 0x3A25D00 + 0x2590;  // CRITICAL_SECTION, held while a frame is drawn
constexpr std::uint32_t kDoorOwner = 0x31ED418;

constexpr std::uint32_t kSetting_bPreloadLinkedAreas = 0x2F34540;
constexpr std::uint32_t kSetting_fTeleportPreloadDistance = 0x2F34528;
constexpr std::uint32_t kSetting_uInteriorCellBuffer = 0x2EDABB0;
constexpr std::uint32_t kSetting_fPostLoadUpdateTimeMS = 0x2F3BB88;

// ---- Code we recognise or change ----
constexpr std::uint32_t kDoorArrivalCallback = 0x46B830;
// LoadQueuedPriority: lea r13d, [r14+32h], the 50 ms it sleeps between passes while files are still loading
constexpr std::uint32_t kLoadSleep = 0x17AF973;
// The script engine, told that the player has arrived: movss xmm1, [fPostLoadUpdateTimeMS:Papyrus]. It then does
// nothing but run scripts for that long (500 ms), also when they have nothing to do.
constexpr std::uint32_t kScriptTimeLoad = 0x10EB7EB;
// Where the loading screen's own thread handles menus: the return addresses of its two calls
constexpr std::uint32_t kLoadingLoop_ProcessMenuMessages = 0xBD75BA;
constexpr std::uint32_t kLoadingLoop_AdvanceMenus = 0xBD75C6;

// ---- Functions we call ----
constexpr std::uint32_t kFaderMenuName = 0x1A86DD0;    // const BSFixedString& ()
constexpr std::uint32_t kAddMessage = 0x1A89630;       // void(UIMessageQueue*, const BSFixedString&, int type)
constexpr std::uint32_t kLockRead = 0x1659400;         // void(BSReadWriteLock*)
constexpr std::uint32_t kUnlockRead = 0x16596D0;       // void(BSReadWriteLock*)
constexpr std::uint32_t kLookup = 0x21E490;            // TESObjectREFR**(TESObjectREFR** out, uint32* handle), adds a reference
constexpr bool          kLookup_HandleFirst = false;
// In kLookup: test eax, 3FFh, the bits of a reference that hold its count. Addictol's bRefExtended changes them.
constexpr std::uint32_t kRefCountTest = 0x21E52A;
constexpr std::uint32_t kGetTeleport = 0x563150;       // DoorTeleportData*(TESObjectREFR*)
constexpr std::uint32_t kTeleportWorld = 0x2C22F0;     // TESWorldSpace*(DoorTeleportData*)
constexpr std::uint32_t kTeleportPos = 0x2C2080;       // const float*(DoorTeleportData*)
constexpr std::uint32_t kTeleportCell = 0x2C20A0;      // TESObjectCELL*(DoorTeleportData*)
constexpr std::uint32_t kPreloadWorld = 0x2D5240;      // void(TES*, TESWorldSpace*, int x, int y, bool singleCell)
constexpr std::uint32_t kPreloadInterior = 0x2D54B0;   // void(TES*, TESObjectCELL*)
constexpr std::uint32_t kQueuedRefs = 0x4D9130;        // uint32(TESObjectCELL*)
constexpr std::uint32_t kAllCellsLoaded = 0x3684B0;    // bool(GridCellArray*), every cell around the centre is state 4

constexpr CallCheck kCalls[] = {
    // HideLoadingMenu closing the fader
    { 0x2D45E6, kFaderMenuName }, { 0x2D45F7, kAddMessage },
    // the loading screen's loop
    { 0xBD75B5, 0x1A80610 }, { 0xBD75C1, 0x1A81810 },
    // preloading
    { 0xD7C030, kLockRead }, { 0xD7C03E, kUnlockRead }, { 0xD84507, kLookup }, { 0xD7C1AF, kGetTeleport },
    { 0xD7C1B7, kTeleportWorld }, { 0xD7C203, kTeleportPos }, { 0xD7C275, kTeleportCell }, { 0xD7C262, kPreloadWorld },
    { 0xD88B21, kPreloadInterior }, { 0x2D0C85, kQueuedRefs }, { 0x2D0F05, kAllCellsLoaded },
};

// ---- IOManager ----
constexpr std::size_t kIO_ToFinish = 0x13DC;
constexpr std::size_t kIO_Buckets = 0x1448;            // 5 kinds of work for each priority
constexpr std::size_t kIO_ExternalCount = 0x1468;      // unsigned (*)()
constexpr std::size_t kIO_Queued = 0x14B0;
