#pragma once
#include <windows.h>
#include <string>

class CTeraBoxFileSystem;

class CTeraBoxSettingsWindow {
private:
    HWND m_hWnd;
    CTeraBoxFileSystem* m_Parent;
    HWND m_hEdit;
    HWND m_hShortcutsEdit;
    HWND m_hAlistUser;
    HWND m_hAlistPass;
    HWND m_hAlistPort;
    HWND m_hDownloadApiCombo;
    HWND m_hDebugCheck;

    static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);

public:
    CTeraBoxSettingsWindow(CTeraBoxFileSystem* parent);
    void Show(HWND parent);
};
