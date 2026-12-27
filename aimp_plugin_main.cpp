#include "TeraBoxFileSystem.h"
#include "TeraBoxFileInfoProvider.h"
#include "TeraBoxAlbumArtProvider.h"
#include "TeraBoxOptionsFrame.h"
#include "apiMenu.h"
#include "apiPlaylists.h"
#include "apiPlugin.h"
#include <windows.h>
#include <tlhelp32.h>
#include <string>
#include <vector>
#include <mutex>

std::mutex CTeraBoxFileSystem::m_LogMutex;

// Standard Windows marker for the current module's load address
extern "C" IMAGE_DOS_HEADER __ImageBase;

// Explicitly define IID_IAIMPPlugin as it is often missing from C++ headers in
// some SDK versions
static const GUID IID_IAIMPPlugin = {
    0x41494D50, 0x506C, 0x7567, 0x69, 0x6E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// IID_IAIMPActionEvent is already defined in apiActions.h (included via
// apiMenu.h)

// Custom event handler for menu item clicks
class CTeraBoxMenuHandler : public IAIMPActionEvent {
private:
  LONG m_ReferenceCount;
  IAIMPCore *m_Core;
  CTeraBoxFileSystem *m_FileSystem;
  std::string m_Path;

public:
  CTeraBoxMenuHandler(IAIMPCore *Core, CTeraBoxFileSystem *FS, const std::string &Path = "/")
      : m_ReferenceCount(1), m_Core(Core), m_FileSystem(FS), m_Path(Path) {
      if (m_Core) m_Core->AddRef();
      if (m_FileSystem) m_FileSystem->AddRef();
  }
  virtual ~CTeraBoxMenuHandler() {
      if (m_Core) m_Core->Release();
      if (m_FileSystem) m_FileSystem->Release();
  }

  virtual void WINAPI OnExecute(IUnknown *Data) override {
    if (!m_FileSystem)
      return;

    m_FileSystem->Log(("Menu 'Add folder " + m_Path + "' clicked").c_str());

    if (!m_FileSystem->IsAuthorized()) {
      m_FileSystem->ShowAuthWindow();
      return;
    }

    m_FileSystem->AddRootToPlaylist(m_Path);
  }

  virtual HRESULT WINAPI QueryInterface(REFIID riid,
                                        void **ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;

    if (riid == IID_IUnknown || riid == IID_IAIMPActionEvent) {
      *ppvObject = this;
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  virtual ULONG WINAPI AddRef() override {
    return InterlockedIncrement(&m_ReferenceCount);
  }
  virtual ULONG WINAPI Release() override {
    ULONG count = InterlockedDecrement(&m_ReferenceCount);
    if (count == 0)
      delete this;
    return count;
  }
};

// Handler for "Refresh TeraBox..." menu item
class CTeraBoxRefreshHandler : public IAIMPActionEvent {
private:
  LONG m_ReferenceCount;
  CTeraBoxFileSystem *m_FileSystem;

public:
  CTeraBoxRefreshHandler(CTeraBoxFileSystem *FS)
      : m_ReferenceCount(1), m_FileSystem(FS) {
      if (m_FileSystem) m_FileSystem->AddRef();
  }
  virtual ~CTeraBoxRefreshHandler() {
      if (m_FileSystem) m_FileSystem->Release();
  }

  virtual void WINAPI OnExecute(IUnknown *Data) override {
    if (m_FileSystem && m_FileSystem->IsAuthorized()) {
      m_FileSystem->Log("Refresh menu clicked");
      m_FileSystem->RefreshPlaylist();
    }
  }

  virtual HRESULT WINAPI QueryInterface(REFIID riid, void **ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;
    if (riid == IID_IUnknown || riid == IID_IAIMPActionEvent) {
      *ppvObject = this; AddRef(); return S_OK;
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

// Handler for "TeraBox Settings..." menu item
class CTeraBoxSettingsHandler : public IAIMPActionEvent {
private:
  LONG m_ReferenceCount;
  CTeraBoxFileSystem *m_FileSystem;

public:
  CTeraBoxSettingsHandler(CTeraBoxFileSystem *FS)
      : m_ReferenceCount(1), m_FileSystem(FS) {
      if (m_FileSystem) m_FileSystem->AddRef();
  }
  virtual ~CTeraBoxSettingsHandler() {
      if (m_FileSystem) m_FileSystem->Release();
  }

  virtual void WINAPI OnExecute(IUnknown *Data) override {
    if (m_FileSystem) {
      m_FileSystem->Log("Settings menu clicked");
      m_FileSystem->ShowSettingsWindow();
    }
  }

  virtual HRESULT WINAPI QueryInterface(REFIID riid, void **ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;
    if (riid == IID_IUnknown || riid == IID_IAIMPActionEvent) {
      *ppvObject = this; AddRef(); return S_OK;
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

// Handler for "Copy TeraBox direct link" menu item
class CTeraBoxCopyUrlHandler : public IAIMPActionEvent {
private:
  LONG m_ReferenceCount;
  IAIMPCore *m_Core;
  CTeraBoxFileSystem *m_FileSystem;

  void CopyToClipboard(const std::string &text) {
      if (OpenClipboard(nullptr)) {
          EmptyClipboard();
          std::wstring wtext = m_FileSystem->UTF8ToWString(text);
          HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (wtext.size() + 1) * sizeof(wchar_t));
          if (hg) {
              memcpy(GlobalLock(hg), wtext.c_str(), (wtext.size() + 1) * sizeof(wchar_t));
              GlobalUnlock(hg);
              SetClipboardData(CF_UNICODETEXT, hg);
          }
          CloseClipboard();
      }
  }

public:
  CTeraBoxCopyUrlHandler(IAIMPCore *Core, CTeraBoxFileSystem *FS)
      : m_ReferenceCount(1), m_Core(Core), m_FileSystem(FS) {
      if (m_Core) m_Core->AddRef();
      if (m_FileSystem) m_FileSystem->AddRef();
  }
  virtual ~CTeraBoxCopyUrlHandler() {
      if (m_Core) m_Core->Release();
      if (m_FileSystem) m_FileSystem->Release();
  }

  virtual void WINAPI OnExecute(IUnknown *Data) override {
      if (!m_FileSystem || !m_Core) return;
      IAIMPServicePlaylistManager *playMan = nullptr;
      if (SUCCEEDED(m_Core->QueryInterface(IID_IAIMPServicePlaylistManager, (void **)&playMan))) {
          IAIMPPlaylist *pl = nullptr;
          if (SUCCEEDED(playMan->GetActivePlaylist(&pl))) {
              IAIMPObjectList *list = nullptr;
              // AIMP_PLAYLIST_GETFILES_FLAGS_SELECTED_ONLY = 1
              if (SUCCEEDED(pl->GetFiles(1, &list)) && list) {
                  std::string allUrls;
                  for (int i = 0; i < list->GetCount(); ++i) {
                      IAIMPPlaylistItem *item = nullptr;
                      if (SUCCEEDED(list->GetObject(i, IID_IAIMPPlaylistItem, (void **)&item))) {
                          IAIMPString *uri = nullptr;
                          if (SUCCEEDED(item->GetValueAsObject(AIMP_PLAYLISTITEM_PROPID_FILENAME, IID_IAIMPString, (void **)&uri)) && uri) {
                              std::wstring wUri = uri->GetData();
                              if (wUri.find(L"terabox://") == 0) {
                                  std::wstring wPath;
                                  if (wUri.length() >= 11 && wUri.compare(0, 11, L"terabox:///") == 0) wPath = wUri.substr(10);
                                  else if (wUri.length() >= 10 && wUri.compare(0, 10, L"terabox://") == 0) wPath = wUri.substr(9);
                                  std::string path = m_FileSystem->WStringToUTF8(wPath);
                                  if (path.length() > 1 && path.back() == '/') path.pop_back();
                                  if (path.empty() || path[0] != '/') path = "/" + path;
                                  
                                  std::string url = m_FileSystem->GetDirectUrl(path);
                                  if (!url.empty()) {
                                      if (!allUrls.empty()) allUrls += "\r\n";
                                      allUrls += url;
                                  }
                              }
                              uri->Release();
                          }
                          item->Release();
                      }
                  }
                  if (!allUrls.empty()) {
                      CopyToClipboard(allUrls);
                      m_FileSystem->Log("Copied URL(s) to clipboard.");
                  }
                  list->Release();
              }
              pl->Release();
          }
          playMan->Release();
      }
  }

  virtual HRESULT WINAPI QueryInterface(REFIID riid, void **ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;
    if (riid == IID_IUnknown || riid == IID_IAIMPActionEvent) {
      *ppvObject = this; AddRef(); return S_OK;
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

class CTeraBoxPlugin : public IAIMPPlugin {
private:
  LONG m_ReferenceCount;
  IAIMPCore *m_Core;
  CTeraBoxFileSystem *m_FileSystem;
  CTeraBoxFileInfoProvider *m_FileInfoProvider;
  CTeraBoxAlbumArtProvider *m_AlbumArtProvider;
  CTeraBoxOptionsFrame *m_OptionsFrame;
  IAIMPMenuItem *m_MenuItem;
  IAIMPMenuItem *m_RefreshItem;
  IAIMPMenuItem *m_SettingsItem;
  IAIMPMenuItem *m_ContextUrlItem;
  IAIMPMenuItem *m_ParentMenu;
  IAIMPMenuItem *m_ShortcutsSubMenu;
  std::vector<IAIMPMenuItem*> m_ShortcutItems;
  HANDLE m_AListProcess;
  DWORD m_AListPid = 0;
  HANDLE m_WarmupThread = NULL;

  static DWORD WINAPI WarmupThreadProc(LPVOID param) {
      CTeraBoxFileSystem *fs = static_cast<CTeraBoxFileSystem*>(param);
      if (fs) {
          for (int i = 0; i < 10; ++i) {
              if (fs->IsAuthorized()) {
                  fs->Log("Background warmup: AList ready");
                  break;
              }
              Sleep(500);
          }
          fs->Release();
      }
      return 0;
  }

  bool IsAListRunning() {
      bool running = false;
      HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
      if (snap != INVALID_HANDLE_VALUE) {
          PROCESSENTRY32W pe = { sizeof(pe) };
          if (Process32FirstW(snap, &pe)) {
              do {
                  if (_wcsicmp(pe.szExeFile, L"alist.exe") == 0) {
                      running = true;
                      break;
                  }
              } while (Process32NextW(snap, &pe));
          }
          CloseHandle(snap);
      }
      return running;
  }

  void StartAList() {
      if (IsAListRunning()) {
          if (m_FileSystem) m_FileSystem->Log("AList is already running, skipping launch");
          return;
      }

      // Get plugin directory
      WCHAR path[MAX_PATH];
      HMODULE hMod = (HMODULE)&__ImageBase;
      GetModuleFileNameW(hMod, path, MAX_PATH);
      std::wstring dir = path;
      dir = dir.substr(0, dir.find_last_of(L"\\/"));

      std::wstring exePath = dir + L"\\alist.exe";
      if (GetFileAttributesW(exePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
          exePath = dir + L"\\alist\\alist.exe";
      }

      std::wstring command = L"\"" + exePath + L"\" server";

      STARTUPINFOW si = { sizeof(si) };
      PROCESS_INFORMATION pi = { 0 };
      
      if (CreateProcessW(NULL, (LPWSTR)command.c_str(), NULL, NULL, FALSE, 
                         CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, NULL, dir.c_str(), &si, &pi)) {
          m_AListProcess = pi.hProcess;
          m_AListPid = pi.dwProcessId;
          CloseHandle(pi.hThread);
          if (m_FileSystem) m_FileSystem->Log("AList started successfully");
      } else {
          if (m_FileSystem) m_FileSystem->Log("Failed to start alist.exe - make sure it is in the plugin folder (checked both root and alist/ subfolder)");
      }
  }

  void StopAList() {
      if (m_AListProcess) {
          if (m_AListPid != 0) {
              GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, m_AListPid);
          }
          if (WaitForSingleObject(m_AListProcess, 1000) == WAIT_TIMEOUT) {
              TerminateProcess(m_AListProcess, 0);
          }
          CloseHandle(m_AListProcess);
          m_AListProcess = NULL;
          m_AListPid = 0;
      }
  }

public:
  CTeraBoxPlugin()
      : m_ReferenceCount(1), m_Core(nullptr), m_FileSystem(nullptr),
        m_FileInfoProvider(nullptr), m_AlbumArtProvider(nullptr), m_OptionsFrame(nullptr),
        m_MenuItem(nullptr), m_RefreshItem(nullptr),
        m_SettingsItem(nullptr), m_ContextUrlItem(nullptr), m_ParentMenu(nullptr), m_ShortcutsSubMenu(nullptr), m_AListProcess(NULL) {}

  virtual TChar *WINAPI InfoGet(int Index) override {
    switch (Index) {
    case AIMP_PLUGIN_INFO_NAME:
      return (TChar *)L"TeraBox Plugin";
    case AIMP_PLUGIN_INFO_AUTHOR:
      return (TChar *)L"May";
    case AIMP_PLUGIN_INFO_SHORT_DESCRIPTION:
      return (TChar *)L"TeraBox Cloud Storage Support";
    default:
      return nullptr;
    }
  }

  virtual LongWord WINAPI InfoGetCategories() override {
    return AIMP_PLUGIN_CATEGORY_ADDONS;
  }

  virtual HRESULT WINAPI Initialize(IAIMPCore *Core) override {
    m_Core = Core;
    m_Core->AddRef();
    // Register file system
    m_FileSystem = new CTeraBoxFileSystem(m_Core);
    m_FileSystem->AddRef();
    
    StartAList();

    // Non-blocking background AList login warmup
    m_FileSystem->AddRef();
    m_WarmupThread = CreateThread(nullptr, 0, WarmupThreadProc, m_FileSystem, 0, nullptr);

    m_FileSystem->Log("AIMP TeraBox Plugin Initializing...");
    // ServiceIID must be the SERVICE category, not the extension interface
    // IID_IAIMPServiceFileSystems is where AIMP looks for protocol handlers
    m_Core->RegisterExtension(IID_IAIMPServiceFileSystems,
                              (IAIMPExtensionFileSystem *)m_FileSystem);
    m_Core->RegisterExtension(IID_IAIMPExtensionFileExpander,
                              (IAIMPExtensionFileExpander *)m_FileSystem);
    
    m_FileInfoProvider = new CTeraBoxFileInfoProvider(m_Core, m_FileSystem);
    m_Core->RegisterExtension(IID_IAIMPServiceFileInfo,
                               (IAIMPExtensionFileInfoProvider *)m_FileInfoProvider);
    
    m_AlbumArtProvider = new CTeraBoxAlbumArtProvider(m_Core, m_FileSystem);
    m_AlbumArtProvider->AddRef();
    m_Core->RegisterExtension(IID_IAIMPServiceAlbumArt,
                               (IAIMPExtensionAlbumArtProvider *)m_AlbumArtProvider);

    m_OptionsFrame = new CTeraBoxOptionsFrame(m_Core, m_FileSystem);
    m_Core->RegisterExtension(IID_IAIMPServiceOptionsDialog,
                               (IAIMPOptionsDialogFrame *)m_OptionsFrame);

    IAIMPServiceMenuManager *menuManager = nullptr;
    if (SUCCEEDED(m_Core->QueryInterface(IID_IAIMPServiceMenuManager,
                                         (void **)&menuManager))) {
      // Keep only the playlist context menu item ("Копировать ссылку TeraBox").
      // Settings moved to AIMP Options -> Plugins -> TeraBox.
      IAIMPMenuItem *contextParent = nullptr;
      if (SUCCEEDED(menuManager->GetBuiltIn(AIMP_MENUID_PLAYER_PLAYLIST_CONTEXT_FUNCTIONS, &contextParent))) {
          m_Core->CreateObject(IID_IAIMPMenuItem, (void **)&m_ContextUrlItem);
          IAIMPString *cname = nullptr;
          m_Core->CreateObject(IID_IAIMPString, (void **)&cname);
          std::wstring cstr = L"Копировать ссылку TeraBox";
          cname->SetData((TChar *)cstr.c_str(), (int)cstr.length());
          m_ContextUrlItem->SetValueAsObject(AIMP_MENUITEM_PROPID_NAME, cname);
          m_ContextUrlItem->SetValueAsObject(AIMP_MENUITEM_PROPID_PARENT, contextParent);
          CTeraBoxCopyUrlHandler *chandler = new CTeraBoxCopyUrlHandler(m_Core, m_FileSystem);
          m_ContextUrlItem->SetValueAsObject(AIMP_MENUITEM_PROPID_EVENT, (IAIMPActionEvent *)chandler);
          chandler->Release();
          cname->Release();
          contextParent->Release();
      }
      menuManager->Release();
    }
    return S_OK;
  }

  virtual HRESULT WINAPI Finalize() override {
    for (auto item : m_ShortcutItems) {
      item->Release();
    }
    m_ShortcutItems.clear();

    if (m_MenuItem) {
      m_MenuItem->Release();
      m_MenuItem = nullptr;
    }
    if (m_RefreshItem) {
      m_RefreshItem->Release();
      m_RefreshItem = nullptr;
    }
    if (m_SettingsItem) {
      m_SettingsItem->Release();
      m_SettingsItem = nullptr;
    }
    if (m_ContextUrlItem) {
      m_ContextUrlItem->Release();
      m_ContextUrlItem = nullptr;
    }
    if (m_ShortcutsSubMenu) {
      m_ShortcutsSubMenu->Release();
      m_ShortcutsSubMenu = nullptr;
    }
    if (m_ParentMenu) {
      m_ParentMenu->Release();
      m_ParentMenu = nullptr;
    }
    if (m_OptionsFrame) {
      m_Core->UnregisterExtension((IAIMPOptionsDialogFrame *)m_OptionsFrame);
      m_OptionsFrame->Release();
      m_OptionsFrame = nullptr;
    }

    if (m_AlbumArtProvider) {
      m_Core->UnregisterExtension((IAIMPExtensionAlbumArtProvider *)m_AlbumArtProvider);
      m_AlbumArtProvider->Release();
      m_AlbumArtProvider = nullptr;
    }

    if (m_FileInfoProvider) {
      m_Core->UnregisterExtension(
          (IAIMPExtensionFileInfoProvider *)m_FileInfoProvider);
      m_FileInfoProvider->Release();
      m_FileInfoProvider = nullptr;
    }
    if (m_WarmupThread) {
      WaitForSingleObject(m_WarmupThread, 1500);
      CloseHandle(m_WarmupThread);
      m_WarmupThread = NULL;
    }

    if (m_FileSystem) {
      m_FileSystem->Terminate();
      m_Core->UnregisterExtension((IAIMPExtensionFileSystem *)m_FileSystem);
      // Unregister only once per object as long as its the same underlying IUnknown
      m_FileSystem->Release();
      m_FileSystem = nullptr;
    }

    StopAList();

    if (m_Core) {
      m_Core->Release();
      m_Core = nullptr;
    }
    return S_OK;
  }

  virtual void WINAPI SystemNotification(int NotifyID,
                                         IUnknown *Data) override {}

  virtual HRESULT WINAPI QueryInterface(REFIID riid,
                                        void **ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;
    if (riid == IID_IUnknown || riid == IID_IAIMPPlugin) {
      *ppvObject = this;
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  virtual ULONG WINAPI AddRef() override {
    return InterlockedIncrement(&m_ReferenceCount);
  }
  virtual ULONG WINAPI Release() override {
    ULONG count = InterlockedDecrement(&m_ReferenceCount);
    if (count == 0)
      delete this;
    return count;
  }
};

extern "C" __declspec(dllexport) HRESULT WINAPI
AIMPPluginGetHeader(IAIMPPlugin **Header) {
  if (!Header)
    return E_POINTER;
  *Header = new CTeraBoxPlugin();
  return S_OK;
}
