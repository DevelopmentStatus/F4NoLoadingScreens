#pragma once
// Fallout4.exe 1.10.163. Include Addresses.h, not this file.
// From the 1.10.163 decomp, checked against the code of the running game.

constexpr std::uint32_t kGameVersion = 0x010A0A30;  // as F4SE writes it

// ---- Globals ----
constexpr std::uint32_t kTES = 0x5AA4288;
constexpr std::uint32_t kPlayer = 0x5AA4388;
constexpr std::uint32_t kLoadingShown = 0x58D08B3;     // set by ShowLoadingMenu, cleared by HideLoadingMenu
constexpr std::uint32_t kQuietLoading = 0x58D08C0;     // while set, ShowLoadingMenu opens no menu
constexpr std::uint32_t kNullHandle = 0x38CCE04;
constexpr std::uint32_t kUI = 0x58D0898;
constexpr std::uint32_t kUIMessageQueue = 0x58D0AC8;
constexpr std::uint32_t kRenderWindow = 0x609BF90;     // window being drawn to
constexpr std::uint32_t kRendererLock = 0x61E0900 + 0x2590;  // CRITICAL_SECTION, held while a frame is drawn
constexpr std::uint32_t kDoorOwner = 0x59D64C8;

constexpr std::uint32_t kSetting_bPreloadLinkedAreas = 0x3795C18;
constexpr std::uint32_t kSetting_fTeleportPreloadDistance = 0x3795C00;
constexpr std::uint32_t kSetting_uInteriorCellBuffer = 0x36D4870;
constexpr std::uint32_t kSetting_fPostLoadUpdateTimeMS = 0x3815080;

// ---- Code we recognise or change (explained in Addresses_1_11_240.h) ----
constexpr std::uint32_t kDoorArrivalCallback = 0x33D9C0;
constexpr std::uint32_t kLoadSleep = 0x1CA3B5F;
constexpr std::uint32_t kScriptTimeLoad = 0x137367B;
constexpr std::uint32_t kLoadingLoop_ProcessMenuMessages = 0xCBFF35;
constexpr std::uint32_t kLoadingLoop_AdvanceMenus = 0xCBFF41;

// ---- Functions we call ----
constexpr std::uint32_t kFaderMenuName = 0x204B1F0;    // const BSFixedString& ()
constexpr std::uint32_t kAddMessage = 0x204CB90;       // void(UIMessageQueue*, const BSFixedString&, int type)
constexpr std::uint32_t kLockRead = 0x1B10930;         // void(BSReadWriteLock*)
constexpr std::uint32_t kUnlockRead = 0x1B10BF0;       // void(BSReadWriteLock*)
constexpr std::uint32_t kLookup = 0xAB60;              // bool(uint32* handle, TESObjectREFR** out), adds a reference
constexpr bool          kLookup_HandleFirst = true;
constexpr std::uint32_t kRefCountTest = 0;             // not needed, nothing changes the count's bits in this version
constexpr std::uint32_t kGetTeleport = 0x47FC20;       // DoorTeleportData*(TESObjectREFR*)
constexpr std::uint32_t kTeleportWorld = 0xE00D0;      // TESWorldSpace*(DoorTeleportData*)
constexpr std::uint32_t kTeleportPos = 0xDFF90;        // const float*(DoorTeleportData*)
constexpr std::uint32_t kTeleportCell = 0xDFFB0;       // TESObjectCELL*(DoorTeleportData*)
constexpr std::uint32_t kPreloadWorld = 0xFC0D0;       // void(TES*, TESWorldSpace*, int x, int y, bool singleCell)
constexpr std::uint32_t kPreloadInterior = 0xFC340;    // void(TES*, TESObjectCELL*)
constexpr std::uint32_t kQueuedRefs = 0x3C2110;        // uint32(TESObjectCELL*)
constexpr std::uint32_t kAllCellsLoaded = 0x1D2DF0;    // bool(GridCellArray*), every cell around the centre is state 4

constexpr CallCheck kCalls[] = {
    // HideLoadingMenu closing the fader
    { 0xFB596, kFaderMenuName }, { 0xFB5A7, kAddMessage },
    // the loading screen's loop
    { 0xCBFF30, 0x2042430 }, { 0xCBFF3C, 0x2043530 },
    // preloading
    { 0xEBE3A4, kLockRead }, { 0xEBE3BE, kUnlockRead }, { 0xEC524D, kLookup }, { 0xEC5594, kGetTeleport },
    { 0xEC559C, kTeleportWorld }, { 0xEC55E8, kTeleportPos }, { 0xEC566D, kTeleportCell }, { 0xEC5652, kPreloadWorld },
    { 0xEC54E7, kPreloadInterior }, { 0xF80D2, kQueuedRefs }, { 0xF8359, kAllCellsLoaded },
};

// ---- IOManager: 0x80 lower than in 1.11.240 ----
constexpr std::size_t kIO_ToFinish = 0x135C;
constexpr std::size_t kIO_Buckets = 0x13C8;            // 5 kinds of work for each priority
constexpr std::size_t kIO_ExternalCount = 0x13E8;      // unsigned (*)()
constexpr std::size_t kIO_Queued = 0x1430;
