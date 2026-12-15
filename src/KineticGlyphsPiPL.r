#include "AEConfig.h"
#include "AE_EffectVers.h"

#ifndef AE_OS_WIN
    #include <AE_General.r>
#endif

resource 'PiPL' (16000) {
    {
        /* [1] Plug-in Kind */
        Kind {
            AEEffect
        },
        /* [2] Display Name */
        Name {
            "KineticGlyphs"
        },
        /* [3] Effect Category */
        Category {
            "Kinetic Typography"
        },
        /* [4] Entry Point */
#ifdef AE_OS_WIN
    #ifdef AE_PROC_INTELx64
        CodeWin64X86 { "EffectMain" },
    #else
        CodeWin64X86 { "EffectMain" },
    #endif
#elif defined(AE_OS_MAC)
        CodeMacIntel64 { "EffectMain" },
        CodeMacARM64   { "EffectMain" },
#endif
        /* [5] PiPL Version */
        AE_PiPL_Version {
            2,
            0
        },
        /* [6] Effect Spec Version */
        AE_Effect_Spec_Version {
            PF_PLUG_IN_VERSION,
            PF_PLUG_IN_SUBVERS
        },
        /* [7] Effect Version: 1.0.0 Release Build 1
         * (1 << 19) | (0 << 15) | (0 << 11) | (3 << 9) | 1 = 525825
         */
        AE_Effect_Version {
            525825
        },
        /* [8] Info Flags */
        AE_Effect_Info_Flags {
            0
        },
        /* [9] Global OutFlags:
         * PF_OutFlag_DEEP_COLOR_AWARE (1L << 25) = 0x02000000
         */
        AE_Effect_Global_OutFlags {
            0x02000000
        },
        /* [10] Global OutFlags2:
         * PF_OutFlag2_SUPPORTS_SMART_RENDER       (1L << 10) = 0x00000400
         * PF_OutFlag2_FLOAT_COLOR_AWARE           (1L << 12) = 0x00001000
         * PF_OutFlag2_SUPPORTS_THREADED_RENDERING (1L << 27) = 0x08000000
         * Combined = 0x08001400
         */
        AE_Effect_Global_OutFlags_2 {
            0x08001400
        },
        /* [11] Match Name */
        AE_Effect_Match_Name {
            "KG_KineticGlyphs"
        },
        /* [12] Reserved Info */
        AE_Reserved_Info {
            0
        },
        /* [13] Support URL */
        AE_Effect_Support_URL {
            "https://github.com/kineticglyphs/KineticGlyphs"
        }
    }
};
