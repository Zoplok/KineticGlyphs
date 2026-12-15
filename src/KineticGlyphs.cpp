#include "KineticGlyphs.h"
#include "PlatformDialog.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace KineticGlyphs {

namespace {

// Compile-time verification that PiPL resource values match SDK headers
static_assert(
    PF_VERSION(KG_MAJOR_VERSION, KG_MINOR_VERSION, KG_BUG_VERSION, KG_STAGE_VERSION, KG_BUILD_VERSION) ==
        KG_PIPL_VERSION,
    "KG_PIPL_VERSION must match AE_Effect_Version in KineticGlyphsPiPL.r");

static_assert(
    static_cast<uint32_t>(KG_OUT_FLAGS) == 0x02000000u,
    "KG_OUT_FLAGS must match AE_Effect_Global_OutFlags in KineticGlyphsPiPL.r");

static_assert(
    static_cast<uint32_t>(KG_OUT_FLAGS2) == 0x08001400u,
    "KG_OUT_FLAGS2 must match AE_Effect_Global_OutFlags_2 in KineticGlyphsPiPL.r");

// ---------------------------------------------------------------------------
// Portable Little-Endian Serialization Helpers for Arbitrary Data
// ---------------------------------------------------------------------------
void WriteU32LE(uint8_t* dst, uint32_t value) noexcept {
    dst[0] = static_cast<uint8_t>(value & 0xFFu);
    dst[1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((value >> 16) & 0xFFu);
    dst[3] = static_cast<uint8_t>((value >> 24) & 0xFFu);
}

uint32_t ReadU32LE(const uint8_t* src) noexcept {
    return static_cast<uint32_t>(src[0]) |
           (static_cast<uint32_t>(src[1]) << 8) |
           (static_cast<uint32_t>(src[2]) << 16) |
           (static_cast<uint32_t>(src[3]) << 24);
}

std::string DefaultStringForRefcon(const void* refconPV) {
    const auto tag = reinterpret_cast<uintptr_t>(refconPV);
    if (tag == KG_ARB_REFCON_FONT) {
        return GetDefaultSystemFontPath();
    }
    return "Hello World";
}

PF_Err CreateArbStringHandle(
    const PF_InData* inData,
    const std::string& utf8,
    PF_ArbitraryH* outHandle) {
    if (!inData || !outHandle) {
        return PF_Err_BAD_CALLBACK_PARAM;
    }

    ScopedSuite<PF_HandleSuite1> handleSuite(inData, kPFHandleSuite, kPFHandleSuiteVersion1);
    if (!handleSuite) {
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    }

    const uint32_t payloadLen = static_cast<uint32_t>(utf8.size());
    const A_HandleSize totalBytes =
        static_cast<A_HandleSize>(sizeof(KGArbStringHeader)) +
        static_cast<A_HandleSize>(payloadLen) + 1;

    PF_Handle h = handleSuite->host_new_handle(totalBytes);
    if (!h) {
        return PF_Err_OUT_OF_MEMORY;
    }

    void* raw = handleSuite->host_lock_handle(h);
    if (!raw) {
        handleSuite->host_dispose_handle(h);
        return PF_Err_OUT_OF_MEMORY;
    }

    auto* hdr = static_cast<KGArbStringHeader*>(raw);
    hdr->magic      = KG_ARB_MAGIC;
    hdr->version    = KG_ARB_VERSION;
    hdr->byteLength = payloadLen;

    auto* strDst = reinterpret_cast<char*>(hdr + 1);
    if (payloadLen > 0) {
        std::memcpy(strDst, utf8.data(), payloadLen);
    }
    strDst[payloadLen] = '\0';

    handleSuite->host_unlock_handle(h);
    *outHandle = reinterpret_cast<PF_ArbitraryH>(h);
    return PF_Err_NONE;
}

PF_Err ReadArbStringHandle(
    const PF_InData* inData,
    PF_ArbitraryH arbH,
    std::string& outUtf8) {
    outUtf8.clear();
    if (!inData || !arbH) {
        return PF_Err_NONE;
    }

    ScopedSuite<PF_HandleSuite1> handleSuite(inData, kPFHandleSuite, kPFHandleSuiteVersion1);
    if (!handleSuite) {
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    }

    auto h = reinterpret_cast<PF_Handle>(arbH);
    const A_HandleSize handleSize = handleSuite->host_get_handle_size(h);
    if (handleSize < static_cast<A_HandleSize>(sizeof(KGArbStringHeader))) {
        return PF_Err_NONE;
    }

    const void* raw = handleSuite->host_lock_handle(h);
    if (!raw) {
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    }

    const auto* hdr = static_cast<const KGArbStringHeader*>(raw);
    if (hdr->magic == KG_ARB_MAGIC && hdr->version == KG_ARB_VERSION) {
        const size_t maxAvail =
            static_cast<size_t>(handleSize) - sizeof(KGArbStringHeader);
        const size_t safeLen = std::min(static_cast<size_t>(hdr->byteLength), maxAvail);
        const auto* strSrc = reinterpret_cast<const char*>(hdr + 1);
        outUtf8.assign(strSrc, safeLen);
    }

    handleSuite->host_unlock_handle(h);
    return PF_Err_NONE;
}

PF_Err WriteArbStringToExistingOrNewHandle(
    const PF_InData* inData,
    const std::string& utf8,
    PF_ArbitraryH* inOutHandle) {
    if (!inData || !inOutHandle) {
        return PF_Err_BAD_CALLBACK_PARAM;
    }

    if (*inOutHandle == nullptr) {
        return CreateArbStringHandle(inData, utf8, inOutHandle);
    }

    ScopedSuite<PF_HandleSuite1> handleSuite(inData, kPFHandleSuite, kPFHandleSuiteVersion1);
    if (!handleSuite) {
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    }

    const uint32_t payloadLen = static_cast<uint32_t>(utf8.size());
    const A_HandleSize totalBytes =
        static_cast<A_HandleSize>(sizeof(KGArbStringHeader)) +
        static_cast<A_HandleSize>(payloadLen) + 1;

    auto h = reinterpret_cast<PF_Handle>(*inOutHandle);
    PF_Err err = handleSuite->host_resize_handle(totalBytes, &h);
    if (err != PF_Err_NONE) {
        return err;
    }

    void* raw = handleSuite->host_lock_handle(h);
    if (!raw) {
        return PF_Err_OUT_OF_MEMORY;
    }

    auto* hdr = static_cast<KGArbStringHeader*>(raw);
    hdr->magic      = KG_ARB_MAGIC;
    hdr->version    = KG_ARB_VERSION;
    hdr->byteLength = payloadLen;

    auto* strDst = reinterpret_cast<char*>(hdr + 1);
    if (payloadLen > 0) {
        std::memcpy(strDst, utf8.data(), payloadLen);
    }
    strDst[payloadLen] = '\0';

    handleSuite->host_unlock_handle(h);
    *inOutHandle = reinterpret_cast<PF_ArbitraryH>(h);
    return PF_Err_NONE;
}

// ---------------------------------------------------------------------------
// Command Handlers
// ---------------------------------------------------------------------------
PF_Err About(
    PF_InData*  in_data,
    PF_OutData* out_data,
    PF_ParamDef* /*params*/[],
    PF_LayerDef* /*output*/) {
    ScopedSuite<PF_ANSICallbacksSuite1> ansiSuite(
        in_data, kPFANSISuite, kPFANSISuiteVersion1);
    if (ansiSuite && out_data) {
        ansiSuite->sprintf(
            out_data->return_msg,
            "KineticGlyphs v%d.%d.%d\rProcedural MFR-Safe Typography Renderer",
            KG_MAJOR_VERSION,
            KG_MINOR_VERSION,
            KG_BUG_VERSION);
    }
    return PF_Err_NONE;
}

PF_Err GlobalSetup(
    PF_InData*  /*in_data*/,
    PF_OutData* out_data,
    PF_ParamDef* /*params*/[],
    PF_LayerDef* /*output*/) {
    out_data->my_version = PF_VERSION(
        KG_MAJOR_VERSION,
        KG_MINOR_VERSION,
        KG_BUG_VERSION,
        KG_STAGE_VERSION,
        KG_BUILD_VERSION);

    out_data->out_flags  = KG_OUT_FLAGS;
    out_data->out_flags2 = KG_OUT_FLAGS2;
    return PF_Err_NONE;
}

PF_Err ParamsSetup(
    PF_InData*  in_data,
    PF_OutData* out_data,
    PF_ParamDef* /*params*/[],
    PF_LayerDef* /*output*/) {
    PF_Err err = PF_Err_NONE;
    PF_ParamDef def;

    // 1. Edit Text Button (supervised)
    AEFX_CLR_STRUCT(def);
    PF_ADD_BUTTON(
        "Text",
        "Edit Text...",
        0,
        PF_ParamFlag_SUPERVISE,
        KG_DISK_EDIT_TEXT_BTN);

    // 2. Arbitrary Data: UTF-8 Text String (hidden in ECW, persisted in .aep)
    {
        PF_ArbitraryH defaultTextH = nullptr;
        ERR(CreateArbStringHandle(in_data, "Hello World", &defaultTextH));
        if (!err) {
            AEFX_CLR_STRUCT(def);
            PF_ADD_ARBITRARY2(
                "Text Data",
                1,
                1,
                0,
                PF_PUI_NO_ECW_UI | PF_PUI_INVISIBLE,
                defaultTextH,
                KG_DISK_TEXT_ARB,
                reinterpret_cast<void*>(KG_ARB_REFCON_TEXT));
            if (err && defaultTextH) {
                ScopedSuite<PF_HandleSuite1> hs(in_data, kPFHandleSuite, kPFHandleSuiteVersion1);
                if (hs) {
                    hs->host_dispose_handle(reinterpret_cast<PF_Handle>(defaultTextH));
                }
            }
        }
    }

    // 3. Select Font Button (supervised)
    AEFX_CLR_STRUCT(def);
    PF_ADD_BUTTON(
        "Font File",
        "Select Font...",
        0,
        PF_ParamFlag_SUPERVISE,
        KG_DISK_SELECT_FONT_BTN);

    // 4. Arbitrary Data: Font File Path (hidden in ECW, persisted in .aep)
    {
        PF_ArbitraryH defaultFontH = nullptr;
        ERR(CreateArbStringHandle(in_data, GetDefaultSystemFontPath(), &defaultFontH));
        if (!err) {
            AEFX_CLR_STRUCT(def);
            PF_ADD_ARBITRARY2(
                "Font Path Data",
                1,
                1,
                0,
                PF_PUI_NO_ECW_UI | PF_PUI_INVISIBLE,
                defaultFontH,
                KG_DISK_FONT_PATH_ARB,
                reinterpret_cast<void*>(KG_ARB_REFCON_FONT));
            if (err && defaultFontH) {
                ScopedSuite<PF_HandleSuite1> hs(in_data, kPFHandleSuite, kPFHandleSuiteVersion1);
                if (hs) {
                    hs->host_dispose_handle(reinterpret_cast<PF_Handle>(defaultFontH));
                }
            }
        }
    }

    // 5. Animation Progress (0.0% to 100.0%, default 100.0%)
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX(
        "Animation Progress",
        0.0,
        100.0,
        0.0,
        100.0,
        100.0,
        PF_Precision_TENTHS,
        PF_ValueDisplayFlag_PERCENT,
        0,
        KG_DISK_PROGRESS);

    // 6. Character Stagger (0.0 to 1.0, default 0.08)
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX(
        "Character Stagger",
        0.0,
        1.0,
        0.0,
        1.0,
        0.08,
        PF_Precision_HUNDREDTHS,
        0,
        0,
        KG_DISK_STAGGER);

    // 7. Animation Preset Popup
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP(
        "Animation Preset",
        4,
        1,
        "Slide Up & Fade|Scale Pop|Random Scatter|Wave Bounce",
        KG_DISK_PRESET);

    // 8. Font Size (12.0 to 500.0 px, default 96.0)
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX(
        "Font Size",
        12.0,
        500.0,
        12.0,
        500.0,
        96.0,
        PF_Precision_TENTHS,
        0,
        0,
        KG_DISK_FONT_SIZE);

    // 9. Tracking (-50.0 to 200.0 px, default 0.0)
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX(
        "Tracking",
        -50.0,
        200.0,
        -50.0,
        200.0,
        0.0,
        PF_Precision_TENTHS,
        0,
        0,
        KG_DISK_TRACKING);

    // 10. Fill Color (default white: 255, 255, 255)
    AEFX_CLR_STRUCT(def);
    PF_ADD_COLOR(
        "Fill Color",
        255,
        255,
        255,
        KG_DISK_FILL_COLOR);

    // 11. Anchor Position (default center: 50%, 50%)
    AEFX_CLR_STRUCT(def);
    PF_ADD_POINT(
        "Anchor Position",
        50.0,
        50.0,
        FALSE,
        KG_DISK_ANCHOR_POS);

    out_data->num_params = KG_NUM_PARAMS;
    return err;
}

PF_Err HandleArbitrary(
    PF_InData*        in_data,
    PF_OutData*       /*out_data*/,
    PF_ParamDef*      /*params*/[],
    PF_LayerDef*      /*output*/,
    PF_ArbParamsExtra* extra) {
    if (!extra) {
        return PF_Err_BAD_CALLBACK_PARAM;
    }

    PF_Err err = PF_Err_NONE;

    switch (extra->which_function) {
        case PF_Arbitrary_NEW_FUNC: {
            const auto& p = extra->u.new_func_params;
            if (!p.arbPH) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            err = CreateArbStringHandle(in_data, DefaultStringForRefcon(p.refconPV), p.arbPH);
            break;
        }

        case PF_Arbitrary_DISPOSE_FUNC: {
            const auto& p = extra->u.dispose_func_params;
            if (p.arbH) {
                ScopedSuite<PF_HandleSuite1> hs(in_data, kPFHandleSuite, kPFHandleSuiteVersion1);
                if (hs) {
                    hs->host_dispose_handle(reinterpret_cast<PF_Handle>(p.arbH));
                }
            }
            break;
        }

        case PF_Arbitrary_COPY_FUNC: {
            const auto& p = extra->u.copy_func_params;
            if (!p.dst_arbPH) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            std::string str;
            if (p.src_arbH) {
                ERR(ReadArbStringHandle(in_data, p.src_arbH, str));
            } else {
                str = DefaultStringForRefcon(p.refconPV);
            }
            if (!err) {
                ERR(CreateArbStringHandle(in_data, str, p.dst_arbPH));
            }
            break;
        }

        case PF_Arbitrary_FLAT_SIZE_FUNC: {
            const auto& p = extra->u.flat_size_func_params;
            if (!p.flat_data_sizePLu) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            std::string str;
            ERR(ReadArbStringHandle(in_data, p.arbH, str));
            // Serialized layout: [magic u32 LE][version u32 LE][len u32 LE][UTF-8 bytes]
            *p.flat_data_sizePLu = static_cast<A_u_long>(12 + str.size());
            break;
        }

        case PF_Arbitrary_FLATTEN_FUNC: {
            const auto& p = extra->u.flatten_func_params;
            if (!p.flat_dataPV) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            std::string str;
            ERR(ReadArbStringHandle(in_data, p.arbH, str));
            const A_u_long required = static_cast<A_u_long>(12 + str.size());
            if (p.buf_sizeLu < required) {
                return PF_Err_INTERNAL_STRUCT_DAMAGED;
            }
            auto* dst = static_cast<uint8_t*>(p.flat_dataPV);
            WriteU32LE(dst + 0, KG_ARB_MAGIC);
            WriteU32LE(dst + 4, KG_ARB_VERSION);
            WriteU32LE(dst + 8, static_cast<uint32_t>(str.size()));
            if (!str.empty()) {
                std::memcpy(dst + 12, str.data(), str.size());
            }
            break;
        }

        case PF_Arbitrary_UNFLATTEN_FUNC: {
            const auto& p = extra->u.unflatten_func_params;
            if (!p.flat_dataPV || !p.arbPH || p.buf_sizeLu < 12) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            const auto* src = static_cast<const uint8_t*>(p.flat_dataPV);
            const uint32_t magic   = ReadU32LE(src + 0);
            const uint32_t version = ReadU32LE(src + 4);
            const uint32_t byteLen = ReadU32LE(src + 8);
            if (magic != KG_ARB_MAGIC || version != KG_ARB_VERSION ||
                static_cast<A_u_long>(12) + byteLen > p.buf_sizeLu) {
                return PF_Err_INTERNAL_STRUCT_DAMAGED;
            }
            std::string str(reinterpret_cast<const char*>(src + 12), byteLen);
            err = CreateArbStringHandle(in_data, str, p.arbPH);
            break;
        }

        case PF_Arbitrary_INTERP_FUNC: {
            const auto& p = extra->u.interp_func_params;
            if (!p.interpPH) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            PF_ArbitraryH chosen = (p.tF < 0.5) ? p.left_arbH : p.right_arbH;
            std::string str;
            if (chosen) {
                ERR(ReadArbStringHandle(in_data, chosen, str));
            } else {
                str = DefaultStringForRefcon(p.refconPV);
            }
            if (!err) {
                err = CreateArbStringHandle(in_data, str, p.interpPH);
            }
            break;
        }

        case PF_Arbitrary_COMPARE_FUNC: {
            const auto& p = extra->u.compare_func_params;
            if (!p.compareP) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            std::string aStr, bStr;
            ERR(ReadArbStringHandle(in_data, p.a_arbH, aStr));
            ERR(ReadArbStringHandle(in_data, p.b_arbH, bStr));
            if (aStr == bStr) {
                *p.compareP = PF_ArbCompare_EQUAL;
            } else if (aStr < bStr) {
                *p.compareP = PF_ArbCompare_LESS;
            } else {
                *p.compareP = PF_ArbCompare_MORE;
            }
            break;
        }

        case PF_Arbitrary_PRINT_SIZE_FUNC: {
            const auto& p = extra->u.print_size_func_params;
            if (!p.print_sizePLu) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            std::string str;
            ERR(ReadArbStringHandle(in_data, p.arbH, str));
            *p.print_sizePLu = static_cast<A_u_long>(str.size() + 1);
            break;
        }

        case PF_Arbitrary_PRINT_FUNC: {
            const auto& p = extra->u.print_func_params;
            if (!p.print_bufferPC || p.print_sizeLu == 0) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            std::string str;
            ERR(ReadArbStringHandle(in_data, p.arbH, str));
            const size_t copyLen = std::min(str.size(), static_cast<size_t>(p.print_sizeLu - 1));
            if (copyLen > 0) {
                std::memcpy(p.print_bufferPC, str.data(), copyLen);
            }
            p.print_bufferPC[copyLen] = '\0';
            break;
        }

        case PF_Arbitrary_SCAN_FUNC: {
            const auto& p = extra->u.scan_func_params;
            if (!p.arbPH) {
                return PF_Err_BAD_CALLBACK_PARAM;
            }
            std::string str;
            if (p.bufPC && p.bytes_to_scanLu > 0) {
                const size_t len = strnlen(p.bufPC, static_cast<size_t>(p.bytes_to_scanLu));
                str.assign(p.bufPC, len);
            }
            err = CreateArbStringHandle(in_data, str, p.arbPH);
            break;
        }

        default:
            err = PF_Err_UNRECOGNIZED_PARAM_TYPE;
            break;
    }

    return err;
}

PF_Err UserChangedParam(
    PF_InData*                 in_data,
    PF_OutData*                /*out_data*/,
    PF_ParamDef*               params[],
    PF_LayerDef*               /*output*/,
    PF_UserChangedParamExtra*  extra) {
    if (!in_data || !params || !extra) {
        return PF_Err_BAD_CALLBACK_PARAM;
    }

    PF_Err err = PF_Err_NONE;

    if (extra->param_index == KG_EDIT_TEXT_BTN) {
        std::string currentText;
        ERR(ReadArbStringHandle(in_data, params[KG_TEXT_ARB]->u.arb_d.value, currentText));

        std::string updatedText;
        if (!err && ShowTextEditDialog(currentText, updatedText)) {
            ERR(WriteArbStringToExistingOrNewHandle(
                in_data, updatedText, &params[KG_TEXT_ARB]->u.arb_d.value));
            if (!err) {
                params[KG_TEXT_ARB]->uu.change_flags |= PF_ChangeFlag_CHANGED_VALUE;
            }
        }
    } else if (extra->param_index == KG_SELECT_FONT_BTN) {
        std::string currentFontPath;
        ERR(ReadArbStringHandle(in_data, params[KG_FONT_PATH_ARB]->u.arb_d.value, currentFontPath));

        std::string updatedFontPath;
        if (!err && ShowFontFilePickerDialog(currentFontPath, updatedFontPath)) {
            ERR(WriteArbStringToExistingOrNewHandle(
                in_data, updatedFontPath, &params[KG_FONT_PATH_ARB]->u.arb_d.value));
            if (!err) {
                params[KG_FONT_PATH_ARB]->uu.change_flags |= PF_ChangeFlag_CHANGED_VALUE;
            }
        }
    }

    return err;
}

bool IsEmptyLRect(const PF_LRect& r) noexcept {
    return (r.left >= r.right) || (r.top >= r.bottom);
}

void MergeLRect(const PF_LRect& src, PF_LRect& dst) noexcept {
    if (IsEmptyLRect(src)) {
        return;
    }
    if (IsEmptyLRect(dst)) {
        dst = src;
        return;
    }
    dst.left   = std::min(dst.left, src.left);
    dst.top    = std::min(dst.top, src.top);
    dst.right  = std::max(dst.right, src.right);
    dst.bottom = std::max(dst.bottom, src.bottom);
}

void DeleteRenderState(void* preRenderData) {
    delete static_cast<KGRenderState*>(preRenderData);
}

PF_Err PreRender(
    PF_InData*         in_data,
    PF_OutData*        /*out_data*/,
    PF_PreRenderExtra* extra) {
    if (!in_data || !extra) {
        return PF_Err_BAD_CALLBACK_PARAM;
    }

    PF_Err err = PF_Err_NONE;

    // 1. Check out input layer bounds so AE allocates the layer's requested output extent
    PF_RenderRequest req = extra->input->output_request;
    PF_CheckoutResult inResult{};
    ERR(extra->cb->checkout_layer(
        in_data->effect_ref,
        KG_INPUT,
        KG_INPUT,
        &req,
        in_data->current_time,
        in_data->time_step,
        in_data->time_scale,
        &inResult));

    if (!err) {
        MergeLRect(inResult.result_rect, extra->output->result_rect);
        MergeLRect(inResult.max_result_rect, extra->output->max_result_rect);
    }

    // 2. Snapshot all parameters for MFR-safe SmartRender
    auto state = std::make_unique<KGRenderState>();

    const A_long t     = in_data->current_time;
    const A_long step  = in_data->time_step;
    const A_u_long scl = in_data->time_scale;

    {
        ScopedParamCheckout textParam(in_data, KG_TEXT_ARB, t, step, scl);
        ERR(textParam.Error());
        if (!err) {
            ERR(ReadArbStringHandle(
                in_data, textParam.Param().u.arb_d.value, state->renderParams.textUtf8));
        }
    }
    {
        ScopedParamCheckout fontParam(in_data, KG_FONT_PATH_ARB, t, step, scl);
        ERR(fontParam.Error());
        if (!err) {
            ERR(ReadArbStringHandle(
                in_data, fontParam.Param().u.arb_d.value, state->renderParams.fontPathUtf8));
        }
    }
    {
        ScopedParamCheckout progParam(in_data, KG_PROGRESS, t, step, scl);
        ERR(progParam.Error());
        if (!err) {
            state->renderParams.progressPct =
                static_cast<float>(progParam.Param().u.fs_d.value);
        }
    }
    {
        ScopedParamCheckout stagParam(in_data, KG_STAGGER, t, step, scl);
        ERR(stagParam.Error());
        if (!err) {
            state->renderParams.stagger =
                static_cast<float>(stagParam.Param().u.fs_d.value);
        }
    }
    {
        ScopedParamCheckout presetParam(in_data, KG_PRESET, t, step, scl);
        ERR(presetParam.Error());
        if (!err) {
            const int rawPreset = static_cast<int>(presetParam.Param().u.pd.value);
            state->renderParams.preset = static_cast<AnimPreset>(
                std::max(1, std::min(4, rawPreset)));
        }
    }
    {
        ScopedParamCheckout sizeParam(in_data, KG_FONT_SIZE, t, step, scl);
        ERR(sizeParam.Error());
        if (!err) {
            state->renderParams.fontSizePx =
                static_cast<float>(sizeParam.Param().u.fs_d.value);
        }
    }
    {
        ScopedParamCheckout trackParam(in_data, KG_TRACKING, t, step, scl);
        ERR(trackParam.Error());
        if (!err) {
            state->renderParams.trackingPx =
                static_cast<float>(trackParam.Param().u.fs_d.value);
        }
    }
    {
        ScopedParamCheckout colorParam(in_data, KG_FILL_COLOR, t, step, scl);
        ERR(colorParam.Error());
        if (!err) {
            const PF_Pixel& c = colorParam.Param().u.cd.value;
            constexpr float inv255 = 1.0f / 255.0f;
            state->renderParams.fillColor = {
                static_cast<float>(c.red)   * inv255,
                static_cast<float>(c.green) * inv255,
                static_cast<float>(c.blue)  * inv255
            };
        }
    }
    {
        ScopedParamCheckout anchorParam(in_data, KG_ANCHOR_POS, t, step, scl);
        ERR(anchorParam.Error());
        if (!err) {
            state->renderParams.anchorX =
                static_cast<float>(FIX_2_FLOAT(anchorParam.Param().u.td.x_value));
            state->renderParams.anchorY =
                static_cast<float>(FIX_2_FLOAT(anchorParam.Param().u.td.y_value));
        }
    }

    state->renderParams.downsampleX = (in_data->downsample_x.den > 0)
        ? (static_cast<float>(in_data->downsample_x.num) /
           static_cast<float>(in_data->downsample_x.den))
        : 1.0f;
    state->renderParams.downsampleY = (in_data->downsample_y.den > 0)
        ? (static_cast<float>(in_data->downsample_y.num) /
           static_cast<float>(in_data->downsample_y.den))
        : 1.0f;

    if (!err) {
        extra->output->pre_render_data = state.release();
        extra->output->delete_pre_render_data_func = DeleteRenderState;
    }

    return err;
}

PF_Err SmartRender(
    PF_InData*           in_data,
    PF_OutData*          /*out_data*/,
    PF_SmartRenderExtra* extra) {
    if (!in_data || !extra) {
        return PF_Err_BAD_CALLBACK_PARAM;
    }

    const auto* state = static_cast<const KGRenderState*>(extra->input->pre_render_data);
    if (!state) {
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    }

    PF_EffectWorld* outputWorldP = nullptr;
    PF_Err err = extra->cb->checkout_output(in_data->effect_ref, &outputWorldP);
    if (err != PF_Err_NONE || !outputWorldP) {
        return err ? err : PF_Err_INTERNAL_STRUCT_DAMAGED;
    }

    ScopedSuite<PF_WorldSuite2> worldSuite(in_data, kPFWorldSuite, kPFWorldSuiteVersion2);
    if (!worldSuite) {
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    }

    PF_PixelFormat pixelFormat = PF_PixelFormat_INVALID;
    ERR(worldSuite->PF_GetPixelFormat(outputWorldP, &pixelFormat));
    if (err) {
        return err;
    }

    PixelDepth depth = PixelDepth::Depth8;
    switch (pixelFormat) {
        case PF_PixelFormat_ARGB32:
            depth = PixelDepth::Depth8;
            break;
        case PF_PixelFormat_ARGB64:
            depth = PixelDepth::Depth16;
            break;
        case PF_PixelFormat_ARGB128:
            depth = PixelDepth::Depth32F;
            break;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }

    return FontRenderer::RenderToWorld(outputWorldP, depth, state->renderParams);
}

} // namespace

} // namespace KineticGlyphs

// ---------------------------------------------------------------------------
// Exported Entry Points
// ---------------------------------------------------------------------------
extern "C" DllExport PF_Err PluginDataEntryFunction2(
    PF_PluginDataPtr  inPtr,
    PF_PluginDataCB2  inPluginDataCallBackPtr,
    SPBasicSuite*     /*inSPBasicSuitePtr*/,
    const char*       /*inHostName*/,
    const char*       /*inHostVersion*/) {
    PF_Err result = PF_Err_INVALID_CALLBACK;
    PF_REGISTER_EFFECT_EXT2(
        inPtr,
        inPluginDataCallBackPtr,
        "KineticGlyphs",
        "KG_KineticGlyphs",
        "Kinetic Typography",
        AE_RESERVED_INFO,
        "EffectMain",
        "https://github.com/kineticglyphs/KineticGlyphs");
    return result;
}

extern "C" DllExport PF_Err EffectMain(
    PF_Cmd       cmd,
    PF_InData*   in_data,
    PF_OutData*  out_data,
    PF_ParamDef* params[],
    PF_LayerDef* output,
    void*        extra) {
    PF_Err err = PF_Err_NONE;

    try {
        switch (cmd) {
            case PF_Cmd_ABOUT:
                err = KineticGlyphs::About(in_data, out_data, params, output);
                break;

            case PF_Cmd_GLOBAL_SETUP:
                err = KineticGlyphs::GlobalSetup(in_data, out_data, params, output);
                break;

            case PF_Cmd_PARAMS_SETUP:
                err = KineticGlyphs::ParamsSetup(in_data, out_data, params, output);
                break;

            case PF_Cmd_ARBITRARY_CALLBACK:
                err = KineticGlyphs::HandleArbitrary(
                    in_data,
                    out_data,
                    params,
                    output,
                    static_cast<PF_ArbParamsExtra*>(extra));
                break;

            case PF_Cmd_USER_CHANGED_PARAM:
                err = KineticGlyphs::UserChangedParam(
                    in_data,
                    out_data,
                    params,
                    output,
                    static_cast<PF_UserChangedParamExtra*>(extra));
                break;

            case PF_Cmd_SMART_PRE_RENDER:
                err = KineticGlyphs::PreRender(
                    in_data,
                    out_data,
                    static_cast<PF_PreRenderExtra*>(extra));
                break;

            case PF_Cmd_SMART_RENDER:
                err = KineticGlyphs::SmartRender(
                    in_data,
                    out_data,
                    static_cast<PF_SmartRenderExtra*>(extra));
                break;

            case PF_Cmd_SEQUENCE_SETUP:
            case PF_Cmd_SEQUENCE_SETDOWN:
            case PF_Cmd_SEQUENCE_RESETUP:
            case PF_Cmd_GLOBAL_SETDOWN:
                err = PF_Err_NONE;
                break;

            default:
                break;
        }
    } catch (PF_Err thrownErr) {
        err = thrownErr;
    } catch (...) {
        err = PF_Err_INTERNAL_STRUCT_DAMAGED;
    }

    return err;
}
