#pragma once
#include "TeraBoxFileSystem.h"
#include "apiOptions.h"
#include <windows.h>

#define IDC_OPT_BUFFER_EDIT 201
#define IDC_OPT_API_COMBO 202
#define IDC_OPT_DEBUG_CHECK 203
#define IDC_OPT_ALIST_USER 204
#define IDC_OPT_ALIST_PASS 205
#define IDC_OPT_ALIST_PORT 206
#define IDC_OPT_RELOGIN_BTN 207

class CTeraBoxOptionsFrame : public IAIMPOptionsDialogFrame {
private:
    LONG m_ReferenceCount;
    IAIMPCore *m_Core;
    CTeraBoxFileSystem *m_FileSystem;
    HWND m_hWnd;
    HWND m_hBufferEdit;
    HWND m_hApiCombo;
    HWND m_hDebugCheck;
    HWND m_hUserEdit;
    HWND m_hPassEdit;
    HWND m_hPortEdit;
    bool m_Loading;

    void NotifyModified() {
        if (m_Loading || !m_Core) return;
        IAIMPServiceOptionsDialog *dlg = nullptr;
        if (SUCCEEDED(m_Core->QueryInterface(IID_IAIMPServiceOptionsDialog, (void **)&dlg))) {
            dlg->FrameModified(this);
            dlg->Release();
        }
    }

    void LoadValues() {
        if (!m_FileSystem || !m_hWnd) return;
        m_Loading = true;
        SetWindowTextW(m_hBufferEdit, std::to_wstring(m_FileSystem->GetBufferSizeMB()).c_str());
        int apiIdx = (m_FileSystem->GetDownloadApi() == "official") ? 1 : 0;
        SendMessageW(m_hApiCombo, CB_SETCURSEL, apiIdx, 0);
        SendMessageW(m_hDebugCheck, BM_SETCHECK, m_FileSystem->GetDebugLogging() ? BST_CHECKED : BST_UNCHECKED, 0);
        SetWindowTextW(m_hUserEdit, m_FileSystem->UTF8ToWString(m_FileSystem->GetAListUser()).c_str());
        SetWindowTextW(m_hPassEdit, m_FileSystem->UTF8ToWString(m_FileSystem->GetAListPass()).c_str());
        SetWindowTextW(m_hPortEdit, std::to_wstring(m_FileSystem->GetAListPort()).c_str());
        m_Loading = false;
    }

    void SaveValues() {
        if (!m_FileSystem || !m_hWnd) return;
        WCHAR buf[128];

        GetWindowTextW(m_hBufferEdit, buf, 32);
        int mb = _wtoi(buf);
        if (mb >= 1 && mb <= 256) {
            m_FileSystem->SetBufferSizeMB(mb);
        }

        int sel = (int)SendMessageW(m_hApiCombo, CB_GETCURSEL, 0, 0);
        m_FileSystem->SetDownloadApi(sel == 1 ? "official" : "crack");

        bool dbg = (SendMessageW(m_hDebugCheck, BM_GETCHECK, 0, 0) == BST_CHECKED);
        m_FileSystem->SetDebugLogging(dbg);

        WCHAR uBuf[128], pBuf[128], portBuf[32];
        GetWindowTextW(m_hUserEdit, uBuf, 128);
        GetWindowTextW(m_hPassEdit, pBuf, 128);
        GetWindowTextW(m_hPortEdit, portBuf, 32);
        int port = _wtoi(portBuf);
        if (port > 0 && port <= 65535) {
            m_FileSystem->SetAListCreds(
                m_FileSystem->WStringToUTF8(uBuf),
                m_FileSystem->WStringToUTF8(pBuf),
                port
            );
        }
    }

    static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        CTeraBoxOptionsFrame *self = reinterpret_cast<CTeraBoxOptionsFrame *>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
        if (msg == WM_CREATE) {
            CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
            self = reinterpret_cast<CTeraBoxOptionsFrame *>(cs->lpCreateParams);
            SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return 0;
        }
        if (!self) return DefWindowProcW(hWnd, msg, wParam, lParam);

        if (msg == WM_COMMAND) {
            WORD id = LOWORD(wParam);
            WORD code = HIWORD(wParam);
            if (id == IDC_OPT_RELOGIN_BTN && code == BN_CLICKED) {
                if (self->m_FileSystem) self->m_FileSystem->ShowAuthWindow();
                return 0;
            }
            if ((id == IDC_OPT_BUFFER_EDIT || id == IDC_OPT_ALIST_USER ||
                 id == IDC_OPT_ALIST_PASS || id == IDC_OPT_ALIST_PORT) && code == EN_CHANGE) {
                self->NotifyModified();
            } else if (id == IDC_OPT_API_COMBO && code == CBN_SELCHANGE) {
                self->NotifyModified();
            } else if (id == IDC_OPT_DEBUG_CHECK && code == BN_CLICKED) {
                self->NotifyModified();
            }
        }
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }

public:
    CTeraBoxOptionsFrame(IAIMPCore *core, CTeraBoxFileSystem *fs)
        : m_ReferenceCount(1), m_Core(core), m_FileSystem(fs), m_hWnd(NULL),
          m_hBufferEdit(NULL), m_hApiCombo(NULL), m_hDebugCheck(NULL),
          m_hUserEdit(NULL), m_hPassEdit(NULL), m_hPortEdit(NULL), m_Loading(false) {
        if (m_Core) m_Core->AddRef();
        if (m_FileSystem) m_FileSystem->AddRef();
    }

    virtual ~CTeraBoxOptionsFrame() {
        DestroyFrame();
        if (m_FileSystem) m_FileSystem->Release();
        if (m_Core) m_Core->Release();
    }

    virtual HRESULT WINAPI GetName(IAIMPString **S) override {
        if (!S || !m_Core) return E_POINTER;
        if (SUCCEEDED(m_Core->CreateObject(IID_IAIMPString, (void **)S))) {
            (*S)->SetData((TChar *)L"TeraBox", 7);
            return S_OK;
        }
        return E_FAIL;
    }

    virtual HWND WINAPI CreateFrame(HWND ParentWnd) override {
        HINSTANCE hInst = GetModuleHandleW(NULL);
        WNDCLASSEXW wcex = { sizeof(WNDCLASSEXW) };
        wcex.lpfnWndProc = WndProc;
        wcex.hInstance = hInst;
        wcex.lpszClassName = L"TeraBoxOptionsFrameClass";
        wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wcex.hCursor = LoadCursorW(NULL, IDC_ARROW);
        RegisterClassExW(&wcex);

        m_hWnd = CreateWindowW(L"TeraBoxOptionsFrameClass", L"",
            WS_CHILD | WS_VISIBLE, 0, 0, 440, 260, ParentWnd, NULL, hInst, this);

        HFONT hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        auto makeCtrl = [&](LPCWSTR cls, LPCWSTR text, DWORD style, int x, int y, int w, int h, int id) -> HWND {
            HWND hw = CreateWindowW(cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, m_hWnd, (HMENU)(INT_PTR)id, hInst, NULL);
            if (hw && hFont) SendMessageW(hw, WM_SETFONT, (WPARAM)hFont, TRUE);
            return hw;
        };

        makeCtrl(L"STATIC", L"TeraBox (AList) Settings", 0, 16, 14, 300, 20, 0);

        makeCtrl(L"STATIC", L"Buffer Size (MB):", 0, 16, 46, 130, 20, 0);
        m_hBufferEdit = makeCtrl(L"EDIT", L"", WS_BORDER | ES_NUMBER, 150, 43, 80, 22, IDC_OPT_BUFFER_EDIT);

        makeCtrl(L"STATIC", L"Download API:", 0, 16, 78, 130, 20, 0);
        m_hApiCombo = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST, 150, 75, 120, 100, IDC_OPT_API_COMBO);
        SendMessageW(m_hApiCombo, CB_ADDSTRING, 0, (LPARAM)L"crack");
        SendMessageW(m_hApiCombo, CB_ADDSTRING, 0, (LPARAM)L"official");

        m_hDebugCheck = makeCtrl(L"BUTTON", L"Debug log (plugin.log)", BS_AUTOCHECKBOX, 150, 106, 200, 22, IDC_OPT_DEBUG_CHECK);

        makeCtrl(L"STATIC", L"AList User:", 0, 16, 140, 130, 20, 0);
        m_hUserEdit = makeCtrl(L"EDIT", L"", WS_BORDER, 150, 137, 150, 22, IDC_OPT_ALIST_USER);

        makeCtrl(L"STATIC", L"AList Password:", 0, 16, 170, 130, 20, 0);
        m_hPassEdit = makeCtrl(L"EDIT", L"", WS_BORDER | ES_PASSWORD, 150, 167, 150, 22, IDC_OPT_ALIST_PASS);

        makeCtrl(L"STATIC", L"AList Port:", 0, 16, 200, 130, 20, 0);
        m_hPortEdit = makeCtrl(L"EDIT", L"", WS_BORDER | ES_NUMBER, 150, 197, 80, 22, IDC_OPT_ALIST_PORT);

        makeCtrl(L"BUTTON", L"Re-Login (WebView)", BS_PUSHBUTTON, 16, 232, 160, 26, IDC_OPT_RELOGIN_BTN);

        LoadValues();
        return m_hWnd;
    }

    virtual void WINAPI DestroyFrame() override {
        if (m_hWnd && IsWindow(m_hWnd)) {
            DestroyWindow(m_hWnd);
        }
        m_hWnd = NULL;
    }

    virtual void WINAPI Notification(int ID) override {
        if (ID == AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_LOAD) {
            LoadValues();
        } else if (ID == AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_SAVE) {
            SaveValues();
        }
    }

    // IUnknown
    virtual HRESULT WINAPI QueryInterface(REFIID riid, void **ppvObject) override {
        if (!ppvObject) return E_POINTER;
        *ppvObject = nullptr;
        if (riid == IID_IUnknown || riid == IID_IAIMPOptionsDialogFrame) {
            *ppvObject = this;
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    virtual ULONG WINAPI AddRef() override { return InterlockedIncrement(&m_ReferenceCount); }
    virtual ULONG WINAPI Release() override {
        ULONG count = InterlockedDecrement(&m_ReferenceCount);
        if (count == 0) delete this;
        return count;
    }
};
