#include "TeraBoxSettingsWindow.h"
#include "TeraBoxFileSystem.h"

#define IDC_BUFFER_EDIT 101
#define IDC_SAVE_BUTTON 102
#define IDC_SHORTCUTS_EDIT 103
#define IDC_RELOGIN_BUTTON 104
#define IDC_ALIST_USER_EDIT 105
#define IDC_ALIST_PASS_EDIT 106
#define IDC_ALIST_PORT_EDIT 107
#define IDC_DOWNLOAD_API_COMBO 108
#define IDC_DEBUG_CHECK 109

CTeraBoxSettingsWindow::CTeraBoxSettingsWindow(CTeraBoxFileSystem* parent)
    : m_hWnd(NULL), m_Parent(parent), m_hEdit(NULL), m_hShortcutsEdit(NULL),
      m_hAlistUser(NULL), m_hAlistPass(NULL), m_hAlistPort(NULL),
      m_hDownloadApiCombo(NULL), m_hDebugCheck(NULL) {}

void CTeraBoxSettingsWindow::Show(HWND parent) {
    if (m_hWnd && IsWindow(m_hWnd)) {
        ShowWindow(m_hWnd, SW_RESTORE);
        SetForegroundWindow(m_hWnd);
        return;
    }

    WNDCLASSEXW wcex = { sizeof(WNDCLASSEXW) };
    wcex.lpfnWndProc = WndProc;
    wcex.hInstance = GetModuleHandle(NULL);
    wcex.lpszClassName = L"TeraBoxSettingsWindowClass";
    wcex.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wcex.cbWndExtra = sizeof(void*);
    wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassExW(&wcex);

    m_hWnd = CreateWindowW(L"TeraBoxSettingsWindowClass", L"TeraBox Settings",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT,
        450, 580, parent, NULL, GetModuleHandle(NULL), NULL);

    SetWindowLongPtr(m_hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    // Create controls
    CreateWindowW(L"STATIC", L"Streaming Buffer Size (MB):",
        WS_VISIBLE | WS_CHILD, 20, 20, 200, 20, m_hWnd, NULL, GetModuleHandle(NULL), NULL);

    m_hEdit = CreateWindowW(L"EDIT", L"",
        WS_VISIBLE | WS_CHILD | WS_BORDER | ES_NUMBER, 20, 45, 100, 20, m_hWnd, (HMENU)IDC_BUFFER_EDIT, GetModuleHandle(NULL), NULL);

    CreateWindowW(L"STATIC", L"Download API:",
        WS_VISIBLE | WS_CHILD, 150, 20, 110, 20, m_hWnd, NULL, GetModuleHandle(NULL), NULL);

    m_hDownloadApiCombo = CreateWindowW(L"COMBOBOX", L"",
        WS_VISIBLE | WS_CHILD | CBS_DROPDOWNLIST, 150, 43, 120, 100, m_hWnd, (HMENU)IDC_DOWNLOAD_API_COMBO, GetModuleHandle(NULL), NULL);
    SendMessageW(m_hDownloadApiCombo, CB_ADDSTRING, 0, (LPARAM)L"crack");
    SendMessageW(m_hDownloadApiCombo, CB_ADDSTRING, 0, (LPARAM)L"official");

    m_hDebugCheck = CreateWindowW(L"BUTTON", L"Debug log",
        WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX, 290, 44, 120, 22, m_hWnd, (HMENU)IDC_DEBUG_CHECK, GetModuleHandle(NULL), NULL);

    // AList Settings
    CreateWindowW(L"STATIC", L"AList User:", WS_VISIBLE | WS_CHILD, 20, 80, 100, 20, m_hWnd, NULL, GetModuleHandle(NULL), NULL);
    m_hAlistUser = CreateWindowW(L"EDIT", L"", WS_VISIBLE | WS_CHILD | WS_BORDER, 120, 78, 150, 22, m_hWnd, (HMENU)IDC_ALIST_USER_EDIT, GetModuleHandle(NULL), NULL);

    CreateWindowW(L"STATIC", L"AList Pass:", WS_VISIBLE | WS_CHILD, 20, 110, 100, 20, m_hWnd, NULL, GetModuleHandle(NULL), NULL);
    m_hAlistPass = CreateWindowW(L"EDIT", L"", WS_VISIBLE | WS_CHILD | WS_BORDER | ES_PASSWORD, 120, 108, 150, 22, m_hWnd, (HMENU)IDC_ALIST_PASS_EDIT, GetModuleHandle(NULL), NULL);

    CreateWindowW(L"STATIC", L"AList Port:", WS_VISIBLE | WS_CHILD, 280, 80, 70, 20, m_hWnd, NULL, GetModuleHandle(NULL), NULL);
    m_hAlistPort = CreateWindowW(L"EDIT", L"", WS_VISIBLE | WS_CHILD | WS_BORDER | ES_NUMBER, 360, 78, 60, 22, m_hWnd, (HMENU)IDC_ALIST_PORT_EDIT, GetModuleHandle(NULL), NULL);

    CreateWindowW(L"STATIC", L"Folder Shortcuts (Format: Name | /Path):",
        WS_VISIBLE | WS_CHILD, 20, 150, 400, 20, m_hWnd, NULL, GetModuleHandle(NULL), NULL);

    m_hShortcutsEdit = CreateWindowW(L"EDIT", L"",
        WS_VISIBLE | WS_CHILD | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
        20, 175, 400, 250, m_hWnd, (HMENU)IDC_SHORTCUTS_EDIT, GetModuleHandle(NULL), NULL);

    CreateWindowW(L"BUTTON", L"Save",
        WS_VISIBLE | WS_CHILD | BS_DEFPUSHBUTTON, 20, 440, 80, 25, m_hWnd, (HMENU)IDC_SAVE_BUTTON, GetModuleHandle(NULL), NULL);

    CreateWindowW(L"BUTTON", L"Re-Login (WebView)",
        WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON, 110, 440, 130, 25, m_hWnd, (HMENU)IDC_RELOGIN_BUTTON, GetModuleHandle(NULL), NULL);

    // Set current value
    if (m_Parent) {
        std::wstring val = std::to_wstring(m_Parent->GetBufferSizeMB());
        SetWindowTextW(m_hEdit, val.c_str());

        SetWindowTextW(m_hAlistUser, m_Parent->UTF8ToWString(m_Parent->GetAListUser()).c_str());
        SetWindowTextW(m_hAlistPass, m_Parent->UTF8ToWString(m_Parent->GetAListPass()).c_str());
        SetWindowTextW(m_hAlistPort, std::to_wstring(m_Parent->GetAListPort()).c_str());

        int apiIdx = (m_Parent->GetDownloadApi() == "official") ? 1 : 0;
        SendMessageW(m_hDownloadApiCombo, CB_SETCURSEL, apiIdx, 0);
        SendMessageW(m_hDebugCheck, BM_SETCHECK, m_Parent->GetDebugLogging() ? BST_CHECKED : BST_UNCHECKED, 0);

        std::wstring shortcutsStr;
        for (const auto& s : m_Parent->GetShortcuts()) {
            shortcutsStr += m_Parent->UTF8ToWString(s.name) + L" | " + m_Parent->UTF8ToWString(s.path) + L"\r\n";
        }
        SetWindowTextW(m_hShortcutsEdit, shortcutsStr.c_str());
    }

    ShowWindow(m_hWnd, SW_SHOW);
    UpdateWindow(m_hWnd);
}

LRESULT CALLBACK CTeraBoxSettingsWindow::WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    CTeraBoxSettingsWindow* window = reinterpret_cast<CTeraBoxSettingsWindow*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));

    switch (message) {
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_SAVE_BUTTON) {
            WCHAR buf[32];
            GetWindowTextW(window->m_hEdit, buf, 32);
            int mb = _wtoi(buf);
            if (mb > 0 && window->m_Parent) {
                window->m_Parent->SetBufferSizeMB(mb);
                
                // Parse shortcuts
                std::vector<CTeraBoxFileSystem::FolderShortcut> shortcuts;
                int len = GetWindowTextLengthW(window->m_hShortcutsEdit);
                if (len > 0) {
                    std::vector<WCHAR> buffer(len + 1);
                    GetWindowTextW(window->m_hShortcutsEdit, buffer.data(), len + 1);
                    std::wstring text(buffer.data());
                    
                    size_t start = 0;
                    size_t end = text.find(L"\r\n");
                    while (true) {
                        std::wstring line = (end == std::wstring::npos) ? text.substr(start) : text.substr(start, end - start);
                        if (!line.empty()) {
                            size_t sep = line.find(L"|");
                            if (sep != std::wstring::npos) {
                                std::wstring name = line.substr(0, sep);
                                std::wstring path = line.substr(sep + 1);
                                // Trim
                                name.erase(0, name.find_first_not_of(L" "));
                                name.erase(name.find_last_not_of(L" ") + 1);
                                path.erase(0, path.find_first_not_of(L" "));
                                path.erase(path.find_last_not_of(L" ") + 1);
                                
                                if (!name.empty() && !path.empty()) {
                                    shortcuts.push_back({ window->m_Parent->WStringToUTF8(name), window->m_Parent->WStringToUTF8(path) });
                                }
                            }
                        }
                        if (end == std::wstring::npos) break;
                        start = end + 2;
                        end = text.find(L"\r\n", start);
                    }
                }
                window->m_Parent->SetShortcuts(shortcuts);

                // AList Credentials
                WCHAR uBuf[128], pBuf[128], portBuf[32];
                GetWindowTextW(window->m_hAlistUser, uBuf, 128);
                GetWindowTextW(window->m_hAlistPass, pBuf, 128);
                GetWindowTextW(window->m_hAlistPort, portBuf, 32);
                window->m_Parent->SetAListCreds(window->m_Parent->WStringToUTF8(uBuf), 
                                              window->m_Parent->WStringToUTF8(pBuf), 
                                              _wtoi(portBuf));

                int sel = (int)SendMessageW(window->m_hDownloadApiCombo, CB_GETCURSEL, 0, 0);
                window->m_Parent->SetDownloadApi(sel == 1 ? "official" : "crack");
                bool dbg = SendMessageW(window->m_hDebugCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
                window->m_Parent->SetDebugLogging(dbg);

                MessageBoxW(hWnd, L"Settings saved successfully! AIMP needs to be restarted for all changes to take effect.", L"TeraBox Settings", MB_OK | MB_ICONINFORMATION);
                PostMessage(hWnd, WM_CLOSE, 0, 0);
            } else {
                MessageBoxW(hWnd, L"Please enter a valid number (1-256 MB).", L"Error", MB_OK | MB_ICONERROR);
            }
        }
        else if (LOWORD(wParam) == IDC_RELOGIN_BUTTON) {
            if (window->m_Parent) {
                MessageBoxW(hWnd, L"Please login again to renew your session.", L"TeraBox Re-Login", MB_OK | MB_ICONINFORMATION);
                window->m_Parent->ShowAuthWindow();
                PostMessage(hWnd, WM_CLOSE, 0, 0);
            }
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hWnd);
        break;
    case WM_DESTROY:
        if (window) window->m_hWnd = NULL;
        break;
    default:
        return DefWindowProcW(hWnd, message, wParam, lParam);
    }
    return 0;
}
