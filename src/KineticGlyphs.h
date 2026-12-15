#pragma once

#include "AEConfig.h"
#include "entry.h"
#include "AE_Effect.h"
#include "AE_EffectCB.h"
#include "AE_EffectCBSuites.h"
#include "AE_Macros.h"
#include "Param_Utils.h"
#include "Smart_Utils.h"
#include "SPBasic.h"

#include "FontRenderer.h"

#include <cstdint>
#include <string>

#ifdef AE_OS_WIN
    #include <windows.h>
#endif

// ---------------------------------------------------------------------------
// Version & PiPL Synchronization Constants
// ---------------------------------------------------------------------------
#define KG_MAJOR_VERSION    1
#define KG_MINOR_VERSION    0
#define KG_BUG_VERSION      0
#define KG_STAGE_VERSION    PF_Stage_RELEASE
#define KG_BUILD_VERSION    1

// Must match AE_Effect_Version in KineticGlyphsPiPL.r
#define KG_PIPL_VERSION     525825

// Must match AE_Effect_Global_OutFlags & AE_Effect_Global_OutFlags_2 in KineticGlyphsPiPL.r
#define KG_OUT_FLAGS        PF_OutFlag_DEEP_COLOR_AWARE
#define KG_OUT_FLAGS2       (PF_OutFlag2_SUPPORTS_SMART_RENDER       | \
                             PF_OutFlag2_FLOAT_COLOR_AWARE           | \
                             PF_OutFlag2_SUPPORTS_THREADED_RENDERING)

// ---------------------------------------------------------------------------
// Parameter Indices & Persistent Disk IDs
// ---------------------------------------------------------------------------
enum KGParamIndex {
    KG_INPUT = 0,
    KG_EDIT_TEXT_BTN,
    KG_TEXT_ARB,
    KG_SELECT_FONT_BTN,
    KG_FONT_PATH_ARB,
    KG_PROGRESS,
    KG_STAGGER,
    KG_PRESET,
    KG_FONT_SIZE,
    KG_TRACKING,
    KG_FILL_COLOR,
    KG_ANCHOR_POS,
    KG_NUM_PARAMS
};

enum KGDiskID {
    KG_DISK_EDIT_TEXT_BTN   = 1,
    KG_DISK_TEXT_ARB        = 2,
    KG_DISK_SELECT_FONT_BTN = 3,
    KG_DISK_FONT_PATH_ARB   = 4,
    KG_DISK_PROGRESS        = 5,
    KG_DISK_STAGGER         = 6,
    KG_DISK_PRESET          = 7,
    KG_DISK_FONT_SIZE       = 8,
    KG_DISK_TRACKING        = 9,
    KG_DISK_FILL_COLOR      = 10,
    KG_DISK_ANCHOR_POS      = 11
};

namespace KineticGlyphs {

// Reference constants distinguishing our two Arbitrary Data parameters
inline constexpr uintptr_t KG_ARB_REFCON_TEXT = 0x4B475458u; // 'KGTX'
inline constexpr uintptr_t KG_ARB_REFCON_FONT = 0x4B47464Eu; // 'KGFN'

// Serialized binary header for Arbitrary Data handles
inline constexpr uint32_t KG_ARB_MAGIC   = 0x5453474Bu; // 'KGST'
inline constexpr uint32_t KG_ARB_VERSION = 1u;

struct KGArbStringHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t byteLength; // UTF-8 payload bytes (without null terminator)
};

// SmartFX PreRender -> SmartRender payload
struct KGRenderState {
    RenderParams renderParams;
};

/**
 * Header-only RAII wrapper for acquiring and releasing PICA suites safely under MFR.
 */
template <typename SuiteT>
class ScopedSuite {
public:
    ScopedSuite(const PF_InData* inData, const char* suiteName, int32_t suiteVersion)
        : basic_(inData ? inData->pica_basicP : nullptr)
        , name_(suiteName)
        , version_(suiteVersion) {
        if (basic_ && name_) {
            const void* raw = nullptr;
            if (basic_->AcquireSuite(name_, version_, &raw) == kSPNoError) {
                suite_ = static_cast<const SuiteT*>(raw);
            }
        }
    }

    ~ScopedSuite() {
        if (basic_ && suite_ && name_) {
            basic_->ReleaseSuite(name_, version_);
        }
    }

    ScopedSuite(const ScopedSuite&)            = delete;
    ScopedSuite& operator=(const ScopedSuite&) = delete;

    const SuiteT* operator->() const noexcept { return suite_; }
    explicit operator bool() const noexcept { return suite_ != nullptr; }
    const SuiteT* Get() const noexcept { return suite_; }

private:
    SPBasicSuite*  basic_   = nullptr;
    const char*    name_    = nullptr;
    int32_t        version_ = 0;
    const SuiteT*  suite_   = nullptr;
};

/**
 * RAII guard ensuring checked-out parameters are always checked back in.
 */
class ScopedParamCheckout {
public:
    ScopedParamCheckout(
        PF_InData* inData,
        PF_ParamIndex index,
        A_long time,
        A_long step,
        A_u_long scale)
        : inData_(inData) {
        AEFX_CLR_STRUCT(param_);
        if (inData_) {
            err_ = PF_CHECKOUT_PARAM(inData_, index, time, step, scale, &param_);
            checkedOut_ = (err_ == PF_Err_NONE);
        }
    }

    ~ScopedParamCheckout() {
        if (inData_ && checkedOut_) {
            PF_CHECKIN_PARAM(inData_, &param_);
        }
    }

    ScopedParamCheckout(const ScopedParamCheckout&)            = delete;
    ScopedParamCheckout& operator=(const ScopedParamCheckout&) = delete;

    PF_Err Error() const noexcept { return err_; }
    const PF_ParamDef& Param() const noexcept { return param_; }

private:
    PF_InData*  inData_     = nullptr;
    PF_ParamDef param_{};
    PF_Err      err_        = PF_Err_INTERNAL_STRUCT_DAMAGED;
    bool        checkedOut_ = false;
};

} // namespace KineticGlyphs

// ---------------------------------------------------------------------------
// Exported Entry Points
// ---------------------------------------------------------------------------
extern "C" DllExport PF_Err PluginDataEntryFunction2(
    PF_PluginDataPtr  inPtr,
    PF_PluginDataCB2  inPluginDataCallBackPtr,
    SPBasicSuite*     inSPBasicSuitePtr,
    const char*       inHostName,
    const char*       inHostVersion);

extern "C" DllExport PF_Err EffectMain(
    PF_Cmd       cmd,
    PF_InData*   in_data,
    PF_OutData*  out_data,
    PF_ParamDef* params[],
    PF_LayerDef* output,
    void*        extra);
