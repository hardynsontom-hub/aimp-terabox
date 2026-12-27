#include "TeraBoxAuthWindow.h"
#include "TeraBoxFileSystem.h"

CTeraBoxAuthWindow::CTeraBoxAuthWindow(CTeraBoxFileSystem *parent)
    : m_hWnd(NULL), m_Parent(parent), m_Authenticated(false) {}

void CTeraBoxAuthWindow::Show(HWND parent) {
  m_Authenticated = false;
  if (m_hWnd && IsWindow(m_hWnd)) {
    ShowWindow(m_hWnd, SW_RESTORE);
    SetForegroundWindow(m_hWnd);
    return;
  }

  // Регистрация класса окна (Unicode)
  WNDCLASSEXW wcex = {sizeof(WNDCLASSEXW)};
  wcex.lpfnWndProc = WndProc;
  wcex.hInstance = GetModuleHandle(NULL);
  wcex.lpszClassName = L"TeraBoxAuthWindowClass";
  wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
  wcex.cbWndExtra = sizeof(void *);
  wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
  RegisterClassExW(&wcex);

  // Создание окна (Unicode)
  m_hWnd = CreateWindowW(L"TeraBoxAuthWindowClass", L"TeraBox Login",
                         WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                         1024, 768, parent, NULL, GetModuleHandle(NULL), NULL);

  SetWindowLongPtr(m_hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  ShowWindow(m_hWnd, SW_SHOW);
  UpdateWindow(m_hWnd);

  InitWebView();
}

void CTeraBoxAuthWindow::InitWebView() {
  using namespace Microsoft::WRL;

  // Указываем папку для данных WebView2 в Temp, чтобы избежать проблем с
  // правами доступа
  WCHAR tempPath[MAX_PATH];
  GetTempPathW(MAX_PATH, tempPath);
  wcscat_s(tempPath, L"AIMP_TeraBox_Auth");

  CreateCoreWebView2EnvironmentWithOptions(
      nullptr, tempPath, nullptr,
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [this](HRESULT result, ICoreWebView2Environment *env) -> HRESULT {
            if (m_Parent)
              m_Parent->Log("WebView2 Environment callback triggered");
            if (FAILED(result)) {
              WCHAR errorMsg[256];
              swprintf_s(errorMsg,
                         L"Failed to create WebView2 Environment (0x%08X). "
                         L"Ensure WebView2 Runtime is installed.",
                         result);
              MessageBoxW(m_hWnd, errorMsg, L"Error", MB_OK | MB_ICONERROR);
              return result;
            }
            env->CreateCoreWebView2Controller(
                m_hWnd,
                Callback<
                    ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                    [this](HRESULT result,
                           ICoreWebView2Controller *controller) -> HRESULT {
                      if (FAILED(result) || controller == nullptr) {
                        if (m_Parent)
                          m_Parent->Log("Failed to create WebView2 Controller");
                        return result;
                      }
                      if (m_Parent)
                        m_Parent->Log("WebView2 Controller created");

                      m_controller = controller;
                      m_controller->get_CoreWebView2(&m_webView);

                      // Устанавливаем размер
                      RECT bounds;
                      GetClientRect(m_hWnd, &bounds);
                      m_controller->put_Bounds(bounds);

                      ICoreWebView2Settings *settings;
                      if (SUCCEEDED(m_webView->get_Settings(&settings))) {
                        settings->put_IsScriptEnabled(TRUE);
                        settings->Release();
                      }

                      m_webView->add_NavigationCompleted(
                          Callback<
                              ICoreWebView2NavigationCompletedEventHandler>(
                              [this](ICoreWebView2 *sender,
                                     ICoreWebView2NavigationCompletedEventArgs
                                         *args) -> HRESULT {
                                CheckCookies();
                                return S_OK;
                              })
                              .Get(),
                          nullptr);

                      m_webView->Navigate(L"https://www.terabox.com/main");
                      return S_OK;
                    })
                    .Get());
            return S_OK;
          })
          .Get());
}

void CTeraBoxAuthWindow::CheckCookies() {
  using namespace Microsoft::WRL;
  ComPtr<ICoreWebView2_2> webView2;
  if (m_webView && m_webView.As(&webView2) == S_OK) {
    ComPtr<ICoreWebView2CookieManager> cookieManager;
    webView2->get_CookieManager(&cookieManager);

    // Helper: collect cookies and search for ndus
    auto collectCookies = [this](ICoreWebView2CookieList *cookieList) -> bool {
      if (!cookieList)
        return false;
      UINT32 count = 0;
      cookieList->get_Count(&count);
      
      std::string allCookies;
      bool foundNdus = false;
      std::string ndusValue;

      for (UINT32 i = 0; i < count; ++i) {
        ComPtr<ICoreWebView2Cookie> cookie;
        cookieList->GetValueAtIndex(i, &cookie);
        LPWSTR name = nullptr;
        LPWSTR value = nullptr;
        cookie->get_Name(&name);
        cookie->get_Value(&value);
        if (name && value) {
          std::string sn = ConvertWStringToString(name);
          std::string sv = ConvertWStringToString(value);
          
          if (!allCookies.empty()) allCookies += "; ";
          allCookies += sn + "=" + sv;

          if (sn == "ndus") {
            foundNdus = true;
            ndusValue = sv;
          }
        }
        if (name) CoTaskMemFree(name);
        if (value) CoTaskMemFree(value);
      }
      
      if (foundNdus) {
          if (m_Parent) {
              m_Parent->Log(("Found ndus and " + std::to_string(count) + " other cookies. Syncing to AList...").c_str());
              m_Parent->SetAuth(allCookies); 
          }
          OnAuthSuccess(ndusValue);
          return true;
      }
      return false;
    };

    // Try www first
    cookieManager->GetCookies(
        L"https://www.terabox.com",
        Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [this, cookieManager,
             collectCookies](HRESULT result,
                          ICoreWebView2CookieList *cookieList) -> HRESULT {
              if (m_Parent)
                m_Parent->Log("Checking www.terabox.com cookies...");
              if (!collectCookies(cookieList)) {
                // Try without www
                if (m_Parent)
                  m_Parent->Log("ndus not found on www, trying terabox.com...");
                cookieManager->GetCookies(
                    L"https://terabox.com",
                    Callback<ICoreWebView2GetCookiesCompletedHandler>(
                        [collectCookies](HRESULT r,
                                     ICoreWebView2CookieList *list) -> HRESULT {
                          collectCookies(list);
                          return S_OK;
                        })
                        .Get());
              }
              return S_OK;
            })
            .Get());
  }
}

void CTeraBoxAuthWindow::OnAuthSuccess(const std::string &ndus) {
  if (m_Authenticated)
    return;
  m_Authenticated = true;

  // full cookies are already sent to m_Parent->SetAuth(allCookies) inside collectCookies
  // ndus is just used for confirming we are on the right page
  MessageBoxW(m_hWnd,
              L"Авторизация успешно завершена! Теперь вы можете пользоваться "
              L"облаком в AIMP.",
              L"TeraBox Cloud", MB_OK | MB_ICONINFORMATION);

  // Закрываем окно черед очередь сообщений, чтобы не крашнуть WebView2 в
  // коллбэке
  PostMessage(m_hWnd, WM_CLOSE, 0, 0);
}

LRESULT CALLBACK CTeraBoxAuthWindow::WndProc(HWND hWnd, UINT message,
                                             WPARAM wParam, LPARAM lParam) {
  auto window = reinterpret_cast<CTeraBoxAuthWindow *>(
      GetWindowLongPtr(hWnd, GWLP_USERDATA));
  if (window) {
    if (message == WM_SIZE && window->m_controller) {
      RECT bounds;
      GetClientRect(hWnd, &bounds);
      window->m_controller->put_Bounds(bounds);
    }
    if (message == WM_DESTROY) {
      if (window->m_controller) {
        window->m_controller->Close();
        window->m_controller = nullptr;
        window->m_webView = nullptr;
      }
      window->m_hWnd = NULL;
      return 0;
    }
  }
  return DefWindowProcW(hWnd, message, wParam, lParam);
}

std::string
CTeraBoxAuthWindow::ConvertWStringToString(const std::wstring &wstr) {
  if (wstr.empty())
    return "";
  int size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(),
                                        NULL, 0, NULL, NULL);
  std::string strTo(size_needed, 0);
  WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &strTo[0],
                      size_needed, NULL, NULL);
  return strTo;
}
