#pragma once
#include <WebView2.h>
#include <string>
#include <windows.h>
#include <wrl.h>

class CTeraBoxFileSystem; // Предварительное объявление

class CTeraBoxAuthWindow {
private:
  HWND m_hWnd;
  Microsoft::WRL::ComPtr<ICoreWebView2Controller> m_controller;
  Microsoft::WRL::ComPtr<ICoreWebView2> m_webView;
  CTeraBoxFileSystem *m_Parent;
  bool m_Authenticated;

  static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam,
                                  LPARAM lParam);

public:
  CTeraBoxAuthWindow(CTeraBoxFileSystem *parent);
  void Show(HWND parent);
  void InitWebView();
  void CheckCookies();
  void OnAuthSuccess(const std::string &ndus);

  std::string ConvertWStringToString(const std::wstring &wstr);
};
