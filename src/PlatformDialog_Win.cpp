#include "PlatformDialog.h"

#ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
    #define NOMINMAX
#endif

#include <windows.h>
#include <commdlg.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace KineticGlyphs {

namespace {

constexpr WORD kIdPromptLabel = 1001;
constexpr WORD kIdTextEdit    = 1002;

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

std::wstring NormalizeNewlinesToCRLF(const std::wstring& input) {
    std::wstring out;
    out.reserve(input.size() + 16);
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == L'\r') {
            if (i + 1 < input.size() && input[i + 1] == L'\n') {
                out.append(L"\r\n");
                ++i;
            } else {
                out.append(L"\r\n");
            }
        } else if (input[i] == L'\n') {
            out.append(L"\r\n");
        } else {
            out.push_back(input[i]);
        }
    }
    return out;
}

std::wstring NormalizeNewlinesToLF(const std::wstring& input) {
    std::wstring out;
    out.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == L'\r') {
            if (i + 1 < input.size() && input[i + 1] == L'\n') {
                out.push_back(L'\n');
                ++i;
            } else {
                out.push_back(L'\n');
            }
        } else {
            out.push_back(input[i]);
        }
    }
    return out;
}

class DialogTemplateBuilder {
public:
    void AlignDword() {
        while ((buffer_.size() % 4) != 0) {
            buffer_.push_back(0);
        }
    }

    void AppendWord(WORD w) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&w);
        buffer_.insert(buffer_.end(), bytes, bytes + sizeof(WORD));
    }

    void AppendDword(DWORD d) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&d);
        buffer_.insert(buffer_.end(), bytes, bytes + sizeof(DWORD));
    }

    void AppendWideString(const wchar_t* str) {
        if (!str) {
            AppendWord(0);
            return;
        }
        const size_t len = wcslen(str);
        for (size_t i = 0; i <= len; ++i) {
            AppendWord(static_cast<WORD>(str[i]));
        }
    }

    void BeginDialog(
        DWORD style,
        DWORD exStyle,
        WORD itemCount,
        short x,
        short y,
        short cx,
        short cy,
        const wchar_t* title,
        WORD fontPt,
        const wchar_t* fontName) {
        DLGTEMPLATE tpl{};
        tpl.style = style | DS_SETFONT;
        tpl.dwExtendedStyle = exStyle;
        tpl.cdit = itemCount;
        tpl.x = x;
        tpl.y = y;
        tpl.cx = cx;
        tpl.cy = cy;

        const auto* bytes = reinterpret_cast<const uint8_t*>(&tpl);
        buffer_.insert(buffer_.end(), bytes, bytes + sizeof(DLGTEMPLATE));

        AppendWord(0);             // No menu
        AppendWord(0);             // Default dialog window class
        AppendWideString(title);   // Dialog caption
        AppendWord(fontPt);        // Font point size
        AppendWideString(fontName);// Font typeface
    }

    void AddStandardControl(
        WORD classAtom,
        DWORD style,
        DWORD exStyle,
        short x,
        short y,
        short cx,
        short cy,
        WORD id,
        const wchar_t* text) {
        AlignDword();

        DLGITEMTEMPLATE item{};
        item.style = style | WS_CHILD | WS_VISIBLE;
        item.dwExtendedStyle = exStyle;
        item.x = x;
        item.y = y;
        item.cx = cx;
        item.cy = cy;
        item.id = id;

        const auto* bytes = reinterpret_cast<const uint8_t*>(&item);
        buffer_.insert(buffer_.end(), bytes, bytes + sizeof(DLGITEMTEMPLATE));

        AppendWord(0xFFFF);        // Standard class atom marker
        AppendWord(classAtom);     // 0x0080=Button, 0x0081=Edit, 0x0082=Static
        AppendWideString(text);    // Control text
        AppendWord(0);             // Creation data length = 0
    }

    LPCDLGTEMPLATEW Data() const {
        return reinterpret_cast<LPCDLGTEMPLATEW>(buffer_.data());
    }

private:
    std::vector<uint8_t> buffer_;
};

struct EditDialogContext {
    std::wstring initialText;
    std::wstring resultText;
};

void CenterDialogOnParentOrScreen(HWND hDlg) {
    HWND hOwner = GetParent(hDlg);
    RECT rcDlg{};
    GetWindowRect(hDlg, &rcDlg);
    const int dlgW = rcDlg.right - rcDlg.left;
    const int dlgH = rcDlg.bottom - rcDlg.top;

    RECT rcBounds{};
    if (hOwner && IsWindowVisible(hOwner)) {
        GetWindowRect(hOwner, &rcBounds);
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcBounds, 0);
    }

    const int x = rcBounds.left + ((rcBounds.right - rcBounds.left) - dlgW) / 2;
    const int y = rcBounds.top + ((rcBounds.bottom - rcBounds.top) - dlgH) / 2;
    SetWindowPos(hDlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

INT_PTR CALLBACK EditDialogProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_INITDIALOG: {
            auto* ctx = reinterpret_cast<EditDialogContext*>(lParam);
            SetWindowLongPtrW(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));

            HWND hEdit = GetDlgItem(hDlg, kIdTextEdit);
            if (hEdit && ctx) {
                const std::wstring crlf = NormalizeNewlinesToCRLF(ctx->initialText);
                SetWindowTextW(hEdit, crlf.c_str());
                SendMessageW(hEdit, EM_SETLIMITTEXT, 65535, 0);
                SetFocus(hEdit);
                SendMessageW(hEdit, EM_SETSEL, 0, -1);
            }

            CenterDialogOnParentOrScreen(hDlg);
            return FALSE; // Focus explicitly set
        }

        case WM_COMMAND: {
            const WORD cmdId = LOWORD(wParam);
            if (cmdId == IDOK) {
                auto* ctx = reinterpret_cast<EditDialogContext*>(
                    GetWindowLongPtrW(hDlg, GWLP_USERDATA));
                HWND hEdit = GetDlgItem(hDlg, kIdTextEdit);
                if (ctx && hEdit) {
                    const int len = GetWindowTextLengthW(hEdit);
                    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
                    const int copied = GetWindowTextW(hEdit, buf.data(), len + 1);
                    buf.resize(static_cast<size_t>(copied >= 0 ? copied : 0));
                    ctx->resultText = NormalizeNewlinesToLF(buf);
                }
                EndDialog(hDlg, IDOK);
                return TRUE;
            }
            if (cmdId == IDCANCEL) {
                EndDialog(hDlg, IDCANCEL);
                return TRUE;
            }
            break;
        }

        case WM_CLOSE:
            EndDialog(hDlg, IDCANCEL);
            return TRUE;

        default:
            break;
    }
    return FALSE;
}

bool FileExistsW(const wchar_t* path) {
    const DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

} // namespace

bool ShowTextEditDialog(const std::string& initialUtf8, std::string& outUtf8) {
    DialogTemplateBuilder builder;
    builder.BeginDialog(
        DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU,
        0,
        4,
        0, 0, 280, 148,
        L"KineticGlyphs - Edit Text",
        9,
        L"Segoe UI"
    );

    // 1. Static prompt label
    builder.AddStandardControl(
        0x0082,
        SS_LEFT,
        0,
        10, 8, 260, 12,
        kIdPromptLabel,
        L"Enter text to render and animate (UTF-8 supported):"
    );

    // 2. Multiline edit control
    builder.AddStandardControl(
        0x0081,
        WS_BORDER | WS_TABSTOP | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
        WS_EX_CLIENTEDGE,
        10, 24, 260, 92,
        kIdTextEdit,
        L""
    );

    // 3. OK button
    builder.AddStandardControl(
        0x0080,
        WS_TABSTOP | BS_DEFPUSHBUTTON,
        0,
        162, 124, 50, 16,
        IDOK,
        L"OK"
    );

    // 4. Cancel button
    builder.AddStandardControl(
        0x0080,
        WS_TABSTOP | BS_PUSHBUTTON,
        0,
        220, 124, 50, 16,
        IDCANCEL,
        L"Cancel"
    );

    EditDialogContext ctx;
    ctx.initialText = Utf8ToWide(initialUtf8);

    HWND hParent = GetActiveWindow();
    const INT_PTR res = DialogBoxIndirectParamW(
        nullptr,
        builder.Data(),
        hParent,
        EditDialogProc,
        reinterpret_cast<LPARAM>(&ctx)
    );

    if (res == IDOK) {
        outUtf8 = WideToUtf8(ctx.resultText);
        return true;
    }
    return false;
}

bool ShowFontFilePickerDialog(const std::string& initialPathUtf8, std::string& outPathUtf8) {
    wchar_t fileBuffer[4096] = {};
    std::wstring initialDir = L"C:\\Windows\\Fonts";

    if (!initialPathUtf8.empty()) {
        std::wstring initialWide = Utf8ToWide(initialPathUtf8);
        const size_t slashPos = initialWide.find_last_of(L"\\/");
        if (slashPos != std::wstring::npos) {
            initialDir = initialWide.substr(0, slashPos);
        }
    }

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = GetActiveWindow();
    ofn.lpstrFilter =
        L"Font Files (*.ttf;*.otf;*.ttc)\0*.ttf;*.otf;*.ttc\0"
        L"All Files (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = fileBuffer;
    ofn.nMaxFile = static_cast<DWORD>(sizeof(fileBuffer) / sizeof(fileBuffer[0]));
    ofn.lpstrInitialDir = initialDir.c_str();
    ofn.lpstrTitle = L"KineticGlyphs - Select Font File";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;

    if (GetOpenFileNameW(&ofn) != FALSE) {
        outPathUtf8 = WideToUtf8(std::wstring(fileBuffer));
        return !outPathUtf8.empty();
    }
    return false;
}

std::string GetDefaultSystemFontPath() {
    static const wchar_t* const kCandidates[] = {
        L"C:\\Windows\\Fonts\\arial.ttf",
        L"C:\\Windows\\Fonts\\segoeui.ttf",
        L"C:\\Windows\\Fonts\\calibri.ttf"
    };

    for (const wchar_t* candidate : kCandidates) {
        if (FileExistsW(candidate)) {
            return WideToUtf8(candidate);
        }
    }
    return "C:\\Windows\\Fonts\\arial.ttf";
}

} // namespace KineticGlyphs
