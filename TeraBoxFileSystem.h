#pragma once
#include "TeraBoxAuthWindow.h"
#include "TeraBoxSettingsWindow.h"
#include "TeraBoxClient.h"
#include "apiCore.h"
#include "apiFileManager.h"
#include "apiMessages.h"
#include "apiObjects.h"
#include "apiPlaylists.h"
#include "apiThreading.h"
#include <atomic>
#include <ctime>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include <windows.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;

class CTeraBoxStream : public IAIMPStream {
private:
  struct ReadAheadBlock {
    INT64 start = -1;
    INT64 filled = 0;
    std::vector<unsigned char> data;
    DWORD httpStatus = 0;
  };

  LONG m_ReferenceCount;
  TeraBoxClient *m_Client;
  std::string m_Url;
  std::string m_Path;
  std::function<std::string(const std::string &)> m_RefreshUrlFn;
  INT64 m_Size;
  INT64 m_Position;

  int m_BufferSize;
  std::vector<unsigned char> m_Buffer;
  INT64 m_BufferStart;
  INT64 m_BufferFilled;

  std::future<ReadAheadBlock> m_PrefetchFuture;
  INT64 m_PrefetchStart;

  ReadAheadBlock FetchBlock(INT64 from, std::string &urlRef) {
    ReadAheadBlock block;
    INT64 toFetch = min((INT64)m_BufferSize, m_Size - from);
    if (toFetch <= 0) return block;

    block.data.resize((size_t)toFetch);
    unsigned int downloaded = 0;
    DWORD status = 0;
    bool ok = m_Client->DownloadRange(urlRef, from, (long long)toFetch, block.data.data(), downloaded, status);

    if (!ok && (status == 403 || status == 410) && m_RefreshUrlFn && !m_Path.empty()) {
      std::string newUrl = m_RefreshUrlFn(m_Path);
      if (!newUrl.empty()) {
        urlRef = newUrl;
        downloaded = 0;
        status = 0;
        ok = m_Client->DownloadRange(urlRef, from, (long long)toFetch, block.data.data(), downloaded, status);
      }
    }

    block.start = from;
    block.filled = ok ? (INT64)downloaded : 0;
    block.httpStatus = status;
    return block;
  }

  void StartPrefetch(INT64 nextFrom) {
    if (nextFrom >= m_Size || nextFrom == m_PrefetchStart) return;
    if (m_PrefetchFuture.valid()) {
      auto state = m_PrefetchFuture.wait_for(std::chrono::milliseconds(0));
      if (state != std::future_status::ready) return;
    }
    m_PrefetchStart = nextFrom;
    std::string urlCopy = m_Url;
    m_PrefetchFuture = std::async(std::launch::async, [this, nextFrom, urlCopy]() mutable {
      return FetchBlock(nextFrom, urlCopy);
    });
  }

  bool FillBuffer(INT64 from) {
    if (m_PrefetchFuture.valid() && m_PrefetchStart == from) {
      ReadAheadBlock blk = m_PrefetchFuture.get();
      m_PrefetchStart = -1;
      if (blk.filled > 0) {
        m_Buffer = std::move(blk.data);
        m_BufferStart = blk.start;
        m_BufferFilled = blk.filled;
        StartPrefetch(m_BufferStart + m_BufferFilled);
        return true;
      }
    }

    ReadAheadBlock blk = FetchBlock(from, m_Url);
    m_BufferStart = blk.start;
    m_BufferFilled = blk.filled;
    if (blk.filled > 0) {
      m_Buffer = std::move(blk.data);
      StartPrefetch(m_BufferStart + m_BufferFilled);
      return true;
    }
    return false;
  }

public:
  CTeraBoxStream(TeraBoxClient *client, const std::string &url, INT64 size, int bufferSize,
                 const std::string &path = "",
                 std::function<std::string(const std::string &)> refreshUrlFn = nullptr)
      : m_ReferenceCount(1), m_Client(client), m_Url(url), m_Path(path),
        m_RefreshUrlFn(std::move(refreshUrlFn)), m_Size(size), m_Position(0),
        m_BufferSize(bufferSize), m_BufferStart(-1), m_BufferFilled(0),
        m_PrefetchStart(-1) {
    m_Buffer.reserve(m_BufferSize);
  }

  ~CTeraBoxStream() {
    if (m_PrefetchFuture.valid()) {
      m_PrefetchFuture.wait();
    }
  }

  // IAIMPStream
  virtual INT64 WINAPI GetSize() override { return m_Size; }
  virtual HRESULT WINAPI SetSize(const INT64 Value) override {
    return E_NOTIMPL;
  }
  virtual INT64 WINAPI GetPosition() override { return m_Position; }
  virtual HRESULT WINAPI Seek(const INT64 Offset, int Mode) override {
    switch (Mode) {
    case 0: m_Position = Offset; break;          // Beginning
    case 1: m_Position += Offset; break;         // Current
    case 2: m_Position = m_Size + Offset; break; // End
    }
    if (m_Position < 0) m_Position = 0;
    if (m_Position > m_Size) m_Position = m_Size;
    return S_OK;
  }
  virtual int WINAPI Read(unsigned char *Buffer, unsigned int Count) override {
    if (m_Position >= m_Size) return 0;
    unsigned int toRead = (unsigned int)min((INT64)Count, m_Size - m_Position);

    // Check if current position is within the buffer
    bool inBuffer = (m_BufferStart >= 0 &&
                     m_Position >= m_BufferStart &&
                     m_Position < m_BufferStart + m_BufferFilled);

    if (!inBuffer) {
      // Need to fetch a new block
      if (!FillBuffer(m_Position)) return 0;
    }

    INT64 offsetInBuffer = m_Position - m_BufferStart;
    INT64 available = m_BufferFilled - offsetInBuffer;
    if (available <= 0) return 0;

    unsigned int canRead = (unsigned int)min((INT64)toRead, available);
    memcpy(Buffer, m_Buffer.data() + offsetInBuffer, canRead);
    m_Position += canRead;
    return (int)canRead;
  }
  virtual HRESULT WINAPI Write(unsigned char *Buffer, unsigned int Count,
                               unsigned int *Written) override {
    return E_NOTIMPL;
  }

  // IUnknown
  virtual HRESULT WINAPI QueryInterface(REFIID riid,
                                        void **ppvObject) override {
    if (!ppvObject) return E_POINTER;
    static const GUID IID_IAIMPStream = {0x41494D50, 0x5374, 0x7265, 0x61,
                                         0x6D,       0x00,   0x00,   0x00,
                                         0x00,       0x00,   0x00};
    if (riid == IID_IUnknown || riid == IID_IAIMPStream) {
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

class CTeraBoxFileSystem : public IAIMPExtensionFileSystem,
                           public IAIMPExtensionFileExpander,
                           public IAIMPFileSystemCommandStreaming,
                           public IAIMPFileSystemCommandFileInfo {
public:
  struct FolderShortcut {
      std::string name;
      std::string path;
  };

private:
  LONG m_ReferenceCount;
  IAIMPCore *m_Core;
  std::string m_ndus;
  CTeraBoxAuthWindow *m_AuthWindow;
  CTeraBoxSettingsWindow *m_SettingsWindow;
  TeraBoxClient *m_Client;
  struct DlinkEntry {
    std::string url;
    time_t fetchedAt = 0;
  };
  static constexpr time_t DLINK_TTL_SECONDS = 1800; // 30 minutes

  std::map<std::string, TeraBoxFile> m_FileCache;
  std::map<std::string, DlinkEntry> m_DlinkCache;
  std::recursive_mutex m_CacheMutex;
  static std::mutex m_LogMutex;
  bool m_Authorized;
  int m_BufferSize;
  bool m_DebugLogging = false;
  std::string m_DownloadApi = "crack";

  std::vector<FolderShortcut> m_Shortcuts;
  std::string m_AListUser;
  std::string m_AListPass;
  int m_AListPort;

  HANDLE m_DiscoveryThread = NULL;
  std::atomic<bool> m_DiscoveryCancel{false};
  std::atomic<bool> m_Terminated{false};

  std::wstring GetPluginDir() {
      WCHAR path[MAX_PATH];
      HMODULE hMod = (HMODULE)&__ImageBase;
      GetModuleFileNameW(hMod, path, MAX_PATH);
      std::wstring dir = path;
      return dir.substr(0, dir.find_last_of(L"\\/"));
  }

  std::wstring GetConfigPath() {
      return GetPluginDir() + L"\\config.ini";
  }

  std::wstring GetLogPath() {
      return GetPluginDir() + L"\\plugin.log";
  }

  std::wstring GetDiskCachePath() {
      return GetPluginDir() + L"\\cache.json";
  }

  void LoadDiskCache() {
      FILE *f = nullptr;
      if (_wfopen_s(&f, GetDiskCachePath().c_str(), L"rb") != 0 || !f) return;
      fseek(f, 0, SEEK_END);
      long sz = ftell(f);
      fseek(f, 0, SEEK_SET);
      if (sz <= 0 || sz > 20 * 1024 * 1024) { fclose(f); return; }
      std::string raw(sz, '\0');
      fread(&raw[0], 1, sz, f);
      fclose(f);

      json j = json::parse(raw, nullptr, false);
      if (j.is_discarded() || !j.is_object()) return;

      std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
      for (auto it = j.begin(); it != j.end(); ++it) {
          if (!it.value().is_object()) continue;
          TeraBoxFile tf;
          tf.name = it.value().value("name", "");
          tf.path = it.value().value("path", "");
          tf.fs_id = it.value().value("fs_id", "");
          tf.size = it.value().value("size", 0LL);
          tf.is_dir = it.value().value("is_dir", false);
          if (!tf.name.empty()) m_FileCache[it.key()] = tf;
      }
      Log(("Loaded disk cache entries: " + std::to_string(m_FileCache.size())).c_str());
  }

  void SaveDiskCache() {
      json j = json::object();
      {
          std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
          for (const auto &kv : m_FileCache) {
              if (kv.first == "/") continue;
              j[kv.first] = {
                  {"name", kv.second.name},
                  {"path", kv.second.path},
                  {"fs_id", kv.second.fs_id},
                  {"size", kv.second.size},
                  {"is_dir", kv.second.is_dir}
              };
          }
      }
      std::string raw = j.dump();
      FILE *f = nullptr;
      if (_wfopen_s(&f, GetDiskCachePath().c_str(), L"wb") == 0 && f) {
          fwrite(raw.data(), 1, raw.size(), f);
          fclose(f);
      }
  }

  void LoadConfig() {
      std::wstring cfg = GetConfigPath();
      m_BufferSize = GetPrivateProfileIntW(L"Settings", L"BufferSizeMB", 16, cfg.c_str()) * 1024 * 1024;
      if (m_BufferSize < 1 * 1024 * 1024) m_BufferSize = 1 * 1024 * 1024;
      if (m_BufferSize > 256 * 1024 * 1024) m_BufferSize = 256 * 1024 * 1024;

      m_DebugLogging = GetPrivateProfileIntW(L"Settings", L"Debug", 0, cfg.c_str()) != 0;

      WCHAR apiBuf[32];
      GetPrivateProfileStringW(L"Settings", L"DownloadAPI", L"crack", apiBuf, 32, cfg.c_str());
      m_DownloadApi = (WStringToUTF8(apiBuf) == "official") ? "official" : "crack";

      WCHAR userBuf[128], passBuf[128];
      GetPrivateProfileStringW(L"AList", L"User", L"admin", userBuf, 128, cfg.c_str());
      GetPrivateProfileStringW(L"AList", L"Pass", L"admin", passBuf, 128, cfg.c_str());
      m_AListUser = WStringToUTF8(userBuf);
      m_AListPass = WStringToUTF8(passBuf);
      m_AListPort = GetPrivateProfileIntW(L"AList", L"Port", 5244, cfg.c_str());

      m_Shortcuts.clear();
      int count = GetPrivateProfileIntW(L"Shortcuts", L"Count", 0, cfg.c_str());
      for (int i = 0; i < count; ++i) {
          WCHAR nameBuf[128], pathBuf[512];
          std::wstring keyName = L"Name" + std::to_wstring(i);
          std::wstring keyPath = L"Path" + std::to_wstring(i);
          GetPrivateProfileStringW(L"Shortcuts", keyName.c_str(), L"", nameBuf, 128, cfg.c_str());
          GetPrivateProfileStringW(L"Shortcuts", keyPath.c_str(), L"", pathBuf, 512, cfg.c_str());
          if (nameBuf[0] && pathBuf[0]) {
              m_Shortcuts.push_back({ WStringToUTF8(nameBuf), WStringToUTF8(pathBuf) });
          }
      }
  }

  void SaveConfig() {
      std::wstring configPath = GetConfigPath();
      std::wstring val = std::to_wstring(m_BufferSize / (1024 * 1024));
      WritePrivateProfileStringW(L"Settings", L"BufferSizeMB", val.c_str(), configPath.c_str());
      WritePrivateProfileStringW(L"Settings", L"DownloadAPI", UTF8ToWString(m_DownloadApi).c_str(), configPath.c_str());
      WritePrivateProfileStringW(L"Settings", L"Debug", m_DebugLogging ? L"1" : L"0", configPath.c_str());

      WritePrivateProfileStringW(L"AList", L"User", UTF8ToWString(m_AListUser).c_str(), configPath.c_str());
      WritePrivateProfileStringW(L"AList", L"Pass", UTF8ToWString(m_AListPass).c_str(), configPath.c_str());
      WritePrivateProfileStringW(L"AList", L"Port", std::to_wstring(m_AListPort).c_str(), configPath.c_str());

      WritePrivateProfileStringW(L"Shortcuts", L"Count", std::to_wstring(m_Shortcuts.size()).c_str(), configPath.c_str());
      for (size_t i = 0; i < m_Shortcuts.size(); ++i) {
          std::wstring keyName = L"Name" + std::to_wstring(i);
          std::wstring keyPath = L"Path" + std::to_wstring(i);
          WritePrivateProfileStringW(L"Shortcuts", keyName.c_str(), UTF8ToWString(m_Shortcuts[i].name).c_str(), configPath.c_str());
          WritePrivateProfileStringW(L"Shortcuts", keyPath.c_str(), UTF8ToWString(m_Shortcuts[i].path).c_str(), configPath.c_str());
      }
  }

  void ShowNotification(const std::wstring &msg) {
      if (!m_Core || m_Terminated) return;
      IAIMPServiceMessageDispatcher *md = nullptr;
      if (SUCCEEDED(m_Core->QueryInterface(IID_IAIMPServiceMessageDispatcher, (void **)&md))) {
          md->Send(AIMP_MSG_CMD_SHOW_NOTIFICATION, 0, (void *)msg.c_str());
          md->Release();
      }
  }



  HWND GetAIMPMainWindow() {
    HWND hwnd = NULL;
    IAIMPServiceMessageDispatcher *dispatcher = nullptr;
    if (SUCCEEDED(m_Core->QueryInterface(IID_IAIMPServiceMessageDispatcher,
                                         (void **)&dispatcher))) {
      dispatcher->Send(AIMP_MSG_PROPERTY_HWND, 0, &hwnd);
      dispatcher->Release();
    }
    return hwnd;
  }

public:
  bool IsStorageActive() { 
      return m_Client != nullptr && m_Client->IsStorageConfigured();
  }

  bool IsAuthorized() { 
    if (m_Authorized) return true;
    if (!m_ndus.empty()) {
        m_Authorized = true;
        return true;
    }
    if (!m_Client)
      m_Client = new TeraBoxClient(m_AListUser, m_AListPass, m_AListPort, m_DownloadApi, GetLogPath(), m_DebugLogging);
    m_Authorized = m_Client->IsStorageConfigured();
    return m_Authorized;
  }

  bool EnsureAuthorized(bool showUI = false) {
    if (IsAuthorized()) return true;

    if (showUI) {
      Log("EnsureAuthorized: showing Auth Window...");
      ShowAuthWindow();
    }
    return false;
  }

  void ShowAuthWindow() {
    // Only show from main thread (GetAIMPMainWindow does a SendMessage)
    if (!m_AuthWindow) {
      m_AuthWindow = new CTeraBoxAuthWindow(this);
    }
    m_AuthWindow->Show(GetAIMPMainWindow());
  }

  void ShowSettingsWindow() {
    if (!m_SettingsWindow) {
      m_SettingsWindow = new CTeraBoxSettingsWindow(this);
    }
    m_SettingsWindow->Show(GetAIMPMainWindow());
  }
  CTeraBoxFileSystem(IAIMPCore *Core)
      : m_ReferenceCount(1), m_Core(Core), m_AuthWindow(nullptr),
        m_SettingsWindow(nullptr), m_Client(nullptr), m_Authorized(false), m_BufferSize(16 * 1024 * 1024),
        m_AListUser("admin"), m_AListPass("admin"), m_AListPort(5244) {
    LoadConfig();

    TeraBoxFile root;
    root.name = "";
    root.is_dir = true;
    root.size = 0;
    m_FileCache["/"] = root;
    LoadDiskCache();
  }

  virtual ~CTeraBoxFileSystem() {
    StopDiscovery();
    SaveDiskCache();
    if (m_AuthWindow)
      delete m_AuthWindow;
    if (m_SettingsWindow)
      delete m_SettingsWindow;
    if (m_Client)
      delete m_Client;
  }

  void Terminate() {
      m_Terminated = true;
      StopDiscovery();
  }

  void StopDiscovery() {
      m_DiscoveryCancel = true;
      if (m_DiscoveryThread) {
          // Give it a moment to catch m_DiscoveryCancel
          WaitForSingleObject(m_DiscoveryThread, 2000);
          CloseHandle(m_DiscoveryThread);
          m_DiscoveryThread = NULL;
      }
  }

  // IAIMPPropertyList
  virtual void WINAPI BeginUpdate() override {}
  virtual void WINAPI EndUpdate() override {}
  virtual HRESULT WINAPI Reset() override { return E_NOTIMPL; }
  virtual HRESULT WINAPI GetValueAsFloat(int PropertyID,
                                         double *Value) override {
    return E_NOTIMPL;
  }
  virtual HRESULT WINAPI GetValueAsInt32(int PropertyID, int *Value) override {
    // AIMP_FILESYSTEM_PROPID_SCHEME   = 1 (handled in GetValueAsObject)
    // AIMP_FILESYSTEM_PROPID_READONLY = 2
    if (PropertyID == AIMP_FILESYSTEM_PROPID_READONLY) {
      *Value = 1; // This file system is read-only
      return S_OK;
    }
    return E_NOTIMPL;
  }
  virtual HRESULT WINAPI GetValueAsInt64(int PropertyID,
                                         INT64 *Value) override {
    return E_NOTIMPL;
  }
  virtual HRESULT WINAPI GetValueAsObject(int PropertyID, REFIID riid,
                                          void **Value) override {
    if (PropertyID == AIMP_FILESYSTEM_PROPID_SCHEME) {
        IAIMPString *scheme = nullptr;
        if (SUCCEEDED(m_Core->CreateObject(IID_IAIMPString, (void **)&scheme))) {
            scheme->SetData((TChar *)L"terabox", 7);
            HRESULT hr = scheme->QueryInterface(riid, Value);
            scheme->Release();
            Log("GetValueAsObject: Returning scheme 'terabox'");
            return hr;
        }
    }
    return E_FAIL;
  }
  virtual HRESULT WINAPI SetValueAsFloat(int PropertyID,
                                         const double Value) override {
    return E_NOTIMPL;
  }
  virtual HRESULT WINAPI SetValueAsInt32(int PropertyID, int Value) override {
    return E_NOTIMPL;
  }
  virtual HRESULT WINAPI SetValueAsInt64(int PropertyID,
                                         const INT64 Value) override {
    return E_NOTIMPL;
  }
  virtual HRESULT WINAPI SetValueAsObject(int PropertyID,
                                          IUnknown *Value) override {
    return E_NOTIMPL;
  }

    std::wstring UrlDecode(const std::wstring &value) {
        std::wstring result;
        result.reserve(value.size());
        for (size_t i = 0; i < value.length(); ++i) {
            if (value[i] == L'%' && i + 2 < value.length()) {
                unsigned int hex;
                swscanf_s(value.substr(i + 1, 2).c_str(), L"%x", &hex);
                result += static_cast<wchar_t>(hex);
                i += 2;
            } else if (value[i] == L'+') {
                result += L' ';
            } else {
                result += value[i];
            }
        }
        return result;
    }

  static std::string NormalizeTeraBoxPath(const std::wstring &wUri, std::wstring (*decodeFn)(const std::wstring&), std::string (*toUtf8Fn)(const std::wstring&)) {
    std::wstring wPath;
    if (wUri.compare(0, 11, L"terabox:///") == 0)
      wPath = wUri.substr(10); // keeps leading '/'
    else if (wUri.compare(0, 10, L"terabox://") == 0)
      wPath = L"/" + wUri.substr(10);
    else
      return "";

    wPath = decodeFn(wPath);
    std::string path = toUtf8Fn(wPath);
    if (path.empty() || path[0] != '/') path = "/" + path;
    while (path.find("//") != std::string::npos) path.replace(path.find("//"), 2, "/");
    if (path.length() > 1 && path.back() == '/') path.pop_back();
    return path;
  }

  std::string ParseTeraBoxPath(const std::wstring &wUri) {
    if (wUri.find(L"terabox://") != 0) return "";
    std::wstring wPath;
    if (wUri.compare(0, 11, L"terabox:///") == 0)
      wPath = wUri.substr(10); // keeps leading '/'
    else
      wPath = L"/" + wUri.substr(10);

    wPath = UrlDecode(wPath);
    std::string path = WStringToUTF8(wPath);
    if (path.empty() || path[0] != '/') path = "/" + path;
    while (path.find("//") != std::string::npos) path.replace(path.find("//"), 2, "/");
    if (path.length() > 1 && path.back() == '/') path.pop_back();
    return path;
  }

  // Called by CTeraBoxFileInfoProvider
  HRESULT WINAPI GetFileInfoInternal(IAIMPString *FileURI, IAIMPFileInfo *Info) {
    TChar *uriBody = FileURI->GetData();
    if (!uriBody)
      return E_FAIL;
    std::wstring wUri = uriBody;

    // Filter out URIs that don't belong to us BEFORE locking or logging
    if (wUri.find(L"terabox://") != 0)
      return E_FAIL;

    std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
    // Log((L"GetFileInfo: " + wUri).c_str()); // Too frequent, causes lag

    std::string path = ParseTeraBoxPath(wUri);
    if (path.empty())
      return E_FAIL;

    // Root is always known - no auth needed
    if (path == "/") {
      IAIMPString *name = nullptr;
      if (SUCCEEDED(m_Core->CreateObject(IID_IAIMPString, (void **)&name))) {
        name->SetData((TChar *)L"Root", 4);
        Info->SetValueAsObject(AIMP_FILEINFO_PROPID_TITLE, name);
        name->Release();
      }
      return S_OK;
    }

    // For non-root paths, require auth - BUT DO NOT SHOW UI (background thread!)
    if (!IsAuthorized()) {
      Log(("GetFileInfo: " + path + " NOT AUTHORIZED").c_str());
      return E_FAIL;
    }

    auto it = m_FileCache.find(path);
    if (it != m_FileCache.end()) {
      std::wstring wName = UTF8ToWString(it->second.name);
      IAIMPString *name = nullptr;
      m_Core->CreateObject(IID_IAIMPString, (void **)&name);
      name->SetData((TChar *)wName.c_str(), (int)wName.length());
      Info->SetValueAsObject(AIMP_FILEINFO_PROPID_TITLE, name);
      name->Release();

      if (!it->second.is_dir)
        Info->SetValueAsInt64(AIMP_FILEINFO_PROPID_FILESIZE, it->second.size);

      Log(("GetFileInfo: matched " + path).c_str());
      return S_OK;
    }

    Log(("GetFileInfo: " + path + " NOT FOUND (cache size: " + std::to_string(m_FileCache.size()) + ") - providing basic info to prevent crash").c_str());
    
    // Provide basic info so AIMP doesn't fall back to CreateFileW
    size_t lastSlash = path.find_last_of('/');
    std::string fileName = (lastSlash != std::string::npos) ? path.substr(lastSlash + 1) : path;
    std::wstring wName = UTF8ToWString(fileName);
    IAIMPString *name = nullptr;
    if (SUCCEEDED(m_Core->CreateObject(IID_IAIMPString, (void **)&name))) {
        name->SetData((TChar *)wName.c_str(), (int)wName.length());
        Info->SetValueAsObject(AIMP_FILEINFO_PROPID_TITLE, name);
        name->Release();
    }
    
    // Set file size if possible from URI (not easy, so just S_OK)
    return S_OK;
  }

  // IAIMPExtensionFileExpander
  virtual HRESULT WINAPI
  Expand(IAIMPString *FileName, IAIMPObjectList **List,
         IAIMPProgressCallback *ProgressCallback) override {
    if (!EnsureAuthorized())
      return E_FAIL;

    TChar *uriData = FileName->GetData();
    std::wstring wUri = uriData ? uriData : L"terabox://";
    Log(("Expand called on: " + std::string(wUri.begin(), wUri.end())).c_str());
    std::wstring wPath;
    if (wUri.length() >= 11 && wUri.compare(0, 11, L"terabox:///") == 0)
      wPath = wUri.substr(10);
    else if (wUri.length() >= 10 && wUri.compare(0, 10, L"terabox://") == 0)
      wPath = wUri.substr(9);
    else
      wPath = L"/";

    if (wPath.empty())
      wPath = L"/";

    // Ensure path starts with /
    if (wPath[0] != '/')
      wPath = L"/" + wPath;

    std::string sPath = WStringToUTF8(wPath);
    // Trim trailing slash for API call (except root)
    if (sPath.length() > 1 && sPath.back() == '/')
      sPath.pop_back();

    std::vector<TeraBoxFile> files = m_Client->ListFiles(sPath);
    Log(("Expand: found " + std::to_string(files.size()) + " files").c_str());
    for (const auto &file : files) {
      // Create full path for the item
      std::string fullPath = sPath;
      if (fullPath.empty() || fullPath.back() != '/') fullPath += "/";
      fullPath += file.name;
      while (fullPath.find("//") != std::string::npos) fullPath.replace(fullPath.find("//"), 2, "/");

      m_FileCache[fullPath] = file;

      IAIMPString *fileURI = nullptr;
      m_Core->CreateObject(IID_IAIMPString, (void **)&fileURI);

      // Use triple-slash URI: terabox:///path/to/file
      std::string cleanPath = fullPath;
      if (!cleanPath.empty() && cleanPath[0] == '/')
        cleanPath = cleanPath.substr(1);

      std::wstring wUri = L"terabox:///" + UTF8ToWString(cleanPath);
      if (file.is_dir)
        wUri += L"/";

      Log(("Expand: adding " + WStringToUTF8(wUri)).c_str());

      fileURI->SetData((TChar *)wUri.c_str(), (int)wUri.length());

      if (*List == nullptr) {
        m_Core->CreateObject(IID_IAIMPObjectList, (void **)List);
      }

      (*List)->Add(fileURI);
      fileURI->Release();
    }
    return S_OK;
  }

  std::wstring UTF8ToWString(const std::string &utf8) {
    if (utf8.empty())
      return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, NULL, 0);
    if (len <= 1)
      return L"";
    std::wstring wstr(len - 1, 0);
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &wstr[0], len);
    return wstr;
  }

  std::string WStringToUTF8(const std::wstring &wstr) {
    if (wstr.empty())
      return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), (int)wstr.size(), NULL, 0, NULL, NULL);
    if (len <= 0)
      return "";
    std::string str(len, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), (int)wstr.size(), &str[0], len, NULL, NULL);
    return str;
  }

  // Implementation of methods shared by IAIMPExtensionFileSystem and IAIMPFileSystemCommandFileInfo
  virtual HRESULT WINAPI GetFileAttrs(IAIMPString *FileName,
                                      TAIMPFileAttributes *Attrs) override {
    TChar *data = FileName->GetData();
    if (!data) return E_FAIL;
    std::wstring wUri = data;
    if (wUri.find(L"terabox://") != 0) return E_FAIL;

    std::string path = ParseTeraBoxPath(wUri);
    if (path.empty()) return E_FAIL;

    std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
    ZeroMemory(Attrs, sizeof(TAIMPFileAttributes));
    Attrs->Attributes = 0x01; // READONLY
    
    if (path == "/") {
        Attrs->Attributes |= 0x10; // DIRECTORY
        return S_OK;
    }

    auto it = m_FileCache.find(path);
    if (it != m_FileCache.end()) {
        if (it->second.is_dir) Attrs->Attributes |= 0x10;
        return S_OK;
    }
    return S_OK; // Return S_OK even if not in cache (assume it's a file for now)
  }

  virtual HRESULT WINAPI GetFileSize(IAIMPString *FileName, INT64 *Size) override {
    TChar *data = FileName->GetData();
    if (!data) return E_FAIL;
    std::wstring wUri = data;
    if (wUri.find(L"terabox://") != 0) return E_FAIL;

    std::string path = ParseTeraBoxPath(wUri);
    if (path.empty()) return E_FAIL;

    std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
    auto it = m_FileCache.find(path);
    if (it != m_FileCache.end()) {
        *Size = it->second.size;
        return S_OK;
    }
    *Size = 0;
    return S_OK; 
  }

  virtual HRESULT WINAPI IsFileExists(IAIMPString *FileName) override {
    TChar *data = FileName->GetData();
    if (!data) return S_FALSE;
    std::wstring wUri = data;
    if (wUri.find(L"terabox://") == 0) return S_OK;
    return S_FALSE;
  }

  HRESULT CreateStreamInternal(const std::string &path, IAIMPStream **Stream) {
    Log(("CreateStreamInternal requested for: " + path).c_str(), true);
    std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
    
    if (!IsAuthorized() || m_Terminated) {
        std::string err = m_Client ? m_Client->GetLastError() : "not authorized";
        if (!err.empty()) ShowNotification(L"TeraBox: " + UTF8ToWString(err));
        return E_FAIL;
    }

    auto refreshFn = [this](const std::string &p) -> std::string {
        return this->RefreshDlinkForPath(p);
    };

    auto it = m_FileCache.find(path);
    if (it == m_FileCache.end()) {
        if (IsAudioFile(path)) {
           Log(("CreateStreamInternal: lazy loading for " + path).c_str(), true);
           TeraBoxFile info;
           if (m_Client->GetFileInfoByPath(path, info)) {
               m_FileCache[path] = info;
               std::string dlink = GetDirectUrl(path);
               if (dlink.empty()) {
                   std::string err = m_Client->GetLastError();
                   Log(("CreateStreamInternal: FAILED GetDirectUrl after lazy load for " + path + " | " + err).c_str());
                   ShowNotification(L"TeraBox: " + UTF8ToWString(err.empty() ? "no download link" : err));
                   return E_FAIL;
               }
               *Stream = new CTeraBoxStream(m_Client, dlink, info.size, m_BufferSize, path, refreshFn);
               return S_OK;
           } else {
               std::string err = m_Client->GetLastError();
               ShowNotification(L"TeraBox: " + UTF8ToWString(err.empty() ? "file lookup failed" : err));
           }
        }
        return E_FAIL;
    }
    if (it->second.is_dir) {
      return E_FAIL;
    }

    std::string dlink = GetDlink(it->second.fs_id, path);
    if (dlink.empty()) {
      std::string err = m_Client->GetLastError();
      Log(("CreateStreamInternal: FAILED GetDlink for " + path + " | " + err).c_str());
      ShowNotification(L"TeraBox: " + UTF8ToWString(err.empty() ? "no download link" : err));
      return E_FAIL;
    }

    Log(("CreateStreamInternal: OK " + path).c_str(), true);
    *Stream = new CTeraBoxStream(m_Client, dlink, it->second.size, m_BufferSize, path, refreshFn);
    return S_OK;
  }

  virtual HRESULT WINAPI CreateStream(IAIMPString *FileName, const INT64 Offset,
                                      const INT64 Size, LongWord Flags,
                                      IAIMPStream **Stream) override {
    // Wait up to 15 seconds for AList/auth to become ready.
    // This prevents "Unsupported protocol" on the first click while AList is still starting.
    const int maxWaitMs = 15000;
    const int pollMs    = 200;
    int waited = 0;
    while (!IsAuthorized() && !m_Terminated) {
      if (waited >= maxWaitMs) {
        Log("CreateStream: timed out waiting for authorization");
        return E_FAIL;
      }
      Log("CreateStream: waiting for AList to be ready...");
      Sleep(pollMs);
      waited += pollMs;
    }

    if (m_Terminated) return E_FAIL;

    TChar *uriData = FileName->GetData();
    if (!uriData)
      return E_FAIL;

    std::wstring wUri = uriData;
    std::string cleanPath = ParseTeraBoxPath(wUri);
    if (cleanPath.empty())
      return E_FAIL;

    return CreateStreamInternal(cleanPath, Stream);
  }

  void SetAuth(const std::string &cookies) {
    std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
    m_ndus = cookies;
    m_DlinkCache.clear();
    
    if (!m_Client)
        m_Client = new TeraBoxClient(m_AListUser, m_AListPass, m_AListPort, m_DownloadApi, GetLogPath(), m_DebugLogging);
    
    Log("SetAuth: syncing AList storage...");
    if (m_Client->CreateStorage(cookies)) {
        Log("SetAuth: AList storage successfully synced.");
        m_Authorized = true; 
        SaveConfig();
        
        // Show success notification in AIMP
        IAIMPServiceMessageDispatcher *md = nullptr;
        if (SUCCEEDED(m_Core->QueryInterface(IID_IAIMPServiceMessageDispatcher, (void **)&md))) {
            std::wstring msg = L"TeraBox: Авторизация успешна";
            md->Send(AIMP_MSG_CMD_SHOW_NOTIFICATION, 0, (void *)msg.c_str());
            md->Release();
        }
    } else {
        Log("SetAuth: FAILED to sync AList storage.");
        m_Authorized = m_Client->IsStorageConfigured();
        
        IAIMPServiceMessageDispatcher *md = nullptr;
        if (SUCCEEDED(m_Core->QueryInterface(IID_IAIMPServiceMessageDispatcher, (void **)&md))) {
            std::wstring msg = L"TeraBox: Ошибка синхронизации с AList";
            md->Send(AIMP_MSG_CMD_SHOW_NOTIFICATION, 0, (void *)msg.c_str());
            md->Release();
        }
    }

    Log("SetAuth: setup complete. Refreshing...");
    RefreshPlaylist();
  }

  int GetBufferSizeMB() { return m_BufferSize / (1024 * 1024); }

  void SetBufferSizeMB(int mb) {
      if (mb < 1) mb = 1;
      if (mb > 256) mb = 256;
      m_BufferSize = mb * 1024 * 1024;
      SaveConfig();
      Log(("Buffer size changed to: " + std::to_string(mb) + " MB").c_str());
  }

  const std::vector<FolderShortcut>& GetShortcuts() { return m_Shortcuts; }
  void SetShortcuts(const std::vector<FolderShortcut>& list) {
      m_Shortcuts = list;
      SaveConfig();
      Log("Shortcuts updated.");
  }

  std::string GetAListUser() { return m_AListUser; }
  std::string GetAListPass() { return m_AListPass; }
  int GetAListPort() { return m_AListPort; }
  std::string GetDownloadApi() { return m_DownloadApi; }
  void SetDownloadApi(const std::string &api) {
      m_DownloadApi = (api == "official") ? "official" : "crack";
      if (m_Client) m_Client->ApplyDownloadApiToExisting(m_DownloadApi);
      m_DlinkCache.clear();
      SaveConfig();
      Log(("DownloadAPI set to: " + m_DownloadApi).c_str());
  }

  bool GetDebugLogging() { return m_DebugLogging; }
  void SetDebugLogging(bool enabled) {
      m_DebugLogging = enabled;
      if (m_Client) m_Client->SetDebugLogging(enabled);
      SaveConfig();
  }

  void SetAListCreds(const std::string& u, const std::string& p, int port) {
      m_AListUser = u;
      m_AListPass = p;
      m_AListPort = port;
      if (m_Client) {
          delete m_Client;
          m_Client = nullptr;
      }
      m_Authorized = false;
      SaveConfig();
  }

  void OnAuthSuccess(const std::string &ndus) { SetAuth(ndus); }

  // Public: clear all caches, then re-populate the active playlist
  void RefreshPlaylist() {
    if (!m_Core || !m_Client)
      return;
    Log("RefreshPlaylist: clearing caches...");
    m_DlinkCache.clear();
    // Keep only the root entry
    m_FileCache.clear();
    TeraBoxFile root;
    root.name = "";
    root.is_dir = true;
    root.size = 0;
    m_FileCache["/"] = root;
    AddRootToPlaylist("/");
  }

  struct AddRootCtx {
    IAIMPCore *core;
    CTeraBoxFileSystem *self;
    IAIMPPlaylist *pl;
    std::string path;
  };

  static BOOL CALLBACK DeleteItemFilter(IAIMPPlaylistItem *item, void *userData) {
    IAIMPString *fn = nullptr;
    if (SUCCEEDED(item->GetValueAsObject(AIMP_PLAYLISTITEM_PROPID_FILENAME,
                  IID_IAIMPString, (void **)&fn)) && fn) {
      TChar *data = fn->GetData();
      bool isTB = data && wcsncmp(data, L"terabox://", 10) == 0;
      fn->Release();
      return isTB ? TRUE : FALSE;
    }
    return FALSE;
  }

  // Task to add a track to the playlist in the main thread (to avoid Access Denied)
  class CAddTrackTask : public IAIMPTask {
    LONG m_refCount = 1;
    IAIMPPlaylist *m_playlist;
    IAIMPString *m_uri;

  public:
    CAddTrackTask(IAIMPPlaylist *pl, IAIMPString *uri) : m_playlist(pl), m_uri(uri) {
        if (m_playlist) m_playlist->AddRef();
        if (m_uri) m_uri->AddRef();
    }
    virtual ~CAddTrackTask() {
        if (m_playlist) m_playlist->Release();
        if (m_uri) m_uri->Release();
    }

    // IUnknown
    virtual HRESULT WINAPI QueryInterface(REFIID riid, void **ppvObject) {
        if (!ppvObject) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IAIMPTask) {
            *ppvObject = this;
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    virtual ULONG WINAPI AddRef() { return InterlockedIncrement(&m_refCount); }
    virtual ULONG WINAPI Release() {
        ULONG res = InterlockedDecrement(&m_refCount);
        if (res == 0) delete this;
        return res;
    }

    // IAIMPTask
    virtual void WINAPI Execute(IAIMPTaskOwner *Owner) override {
        if (m_playlist && m_uri) {
            m_playlist->Add(m_uri, AIMP_PLAYLIST_ADD_FLAGS_NOCHECKFORMAT | AIMP_PLAYLIST_ADD_FLAGS_NOEXPAND, -1);
        }
    }
  };

  // Task to add a WHOLE BATCH of tracks at once in the main thread
  class CBatchAddTrackTask : public IAIMPTask {
  private:
    LONG m_refCount;
    IAIMPPlaylist *m_playlist;
    std::vector<std::pair<std::wstring, TeraBoxFile>> m_files;
    IAIMPCore *m_core;
    CTeraBoxFileSystem *m_fs;

  public:
    CBatchAddTrackTask(IAIMPCore *core, IAIMPPlaylist *pl, CTeraBoxFileSystem *fs, std::vector<std::pair<std::wstring, TeraBoxFile>> &&files) 
        : m_refCount(1), m_playlist(pl), m_files(std::move(files)), m_core(core), m_fs(fs) {
        if (m_playlist) m_playlist->AddRef();
        if (m_core) m_core->AddRef();
        if (m_fs) m_fs->AddRef();
    }
    virtual ~CBatchAddTrackTask() { 
        if (m_playlist) m_playlist->Release(); 
        if (m_core) m_core->Release();
        if (m_fs) m_fs->Release();
    }

    virtual HRESULT WINAPI QueryInterface(REFIID riid, void **ppvObject) {
        if (!ppvObject) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IAIMPTask) {
            *ppvObject = this;
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    virtual ULONG WINAPI AddRef() { return InterlockedIncrement(&m_refCount); }
    virtual ULONG WINAPI Release() {
        ULONG res = InterlockedDecrement(&m_refCount);
        if (res == 0) delete this;
        return res;
    }

    virtual void WINAPI Execute(IAIMPTaskOwner *Owner) override {
        if (!m_playlist || !m_core || m_fs->m_Terminated) return;
        
        m_fs->Log("BatchTask: adding items...");
        m_playlist->BeginUpdate();
        
        IAIMPObjectList *list = nullptr;
        if (SUCCEEDED(m_core->CreateObject(IID_IAIMPObjectList, (void **)&list))) {
            for (const auto &pair : m_files) {
                const std::wstring &wUri = pair.first;
                const TeraBoxFile &tbFile = pair.second;
                
                IAIMPFileInfo *info = nullptr;
                if (SUCCEEDED(m_core->CreateObject(IID_IAIMPFileInfo, (void **)&info))) {
                    IAIMPString *str = nullptr;
                    if (SUCCEEDED(m_core->CreateObject(IID_IAIMPString, (void **)&str))) {
                        str->SetData((TChar *)wUri.c_str(), (int)wUri.length());
                        info->SetValueAsObject(AIMP_FILEINFO_PROPID_FILENAME, str);
                        str->Release();
                    }
                    
                    IAIMPString *nameStr = nullptr;
                    if (SUCCEEDED(m_core->CreateObject(IID_IAIMPString, (void **)&nameStr))) {
                        std::wstring wName = m_fs->UTF8ToWString(tbFile.name);
                        nameStr->SetData((TChar *)wName.c_str(), (int)wName.length());
                        info->SetValueAsObject(AIMP_FILEINFO_PROPID_TITLE, nameStr);
                        nameStr->Release();
                    }
                    
                    info->SetValueAsInt64(AIMP_FILEINFO_PROPID_FILESIZE, tbFile.size);

                    list->Add(info);
                    info->Release();
                }
            }
            // Add all at once (1=NOCHECKFORMAT, 8=FILEINFO, 2=NOEXPAND)
            m_playlist->AddList(list, 1 | 8 | 2, -1);
            list->Release();
        }
        
        m_playlist->EndUpdate();
    }
  };

  // Task for general playlist actions that MUST be in main thread
  class CPlaylistActionTask : public IAIMPTask {
  private:
    LONG m_refCount;
    IAIMPPlaylist *m_playlist;
    int m_action; // 0=BeginUpdate, 1=EndUpdate, 2=ClearTeraBoxItems
    CTeraBoxFileSystem *m_fs;
  public:
    CPlaylistActionTask(IAIMPPlaylist *pl, CTeraBoxFileSystem *fs, int action) : m_refCount(1), m_playlist(pl), m_fs(fs), m_action(action) {
        if (m_playlist) m_playlist->AddRef();
        if (m_fs) m_fs->AddRef();
    }
    virtual ~CPlaylistActionTask() { 
        if (m_playlist) m_playlist->Release(); 
        if (m_fs) m_fs->Release();
    }

    virtual HRESULT WINAPI QueryInterface(REFIID riid, void **ppvObject) {
        if (!ppvObject) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IAIMPTask) {
            *ppvObject = this;
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    virtual ULONG WINAPI AddRef() { return InterlockedIncrement(&m_refCount); }
    virtual ULONG WINAPI Release() {
        ULONG res = InterlockedDecrement(&m_refCount);
        if (res == 0) delete this;
        return res;
    }

    virtual void WINAPI Execute(IAIMPTaskOwner *Owner) override {
        if (!m_playlist || m_fs->m_Terminated) return;
        if (m_action == 0) m_playlist->BeginUpdate();
        else if (m_action == 1) m_playlist->EndUpdate();
        else if (m_action == 2) m_playlist->Delete3(0, DeleteItemFilter, nullptr);
    }
  };

  bool IsAudioFile(const std::string &name) {
      size_t dot = name.find_last_of('.');
      if (dot == std::string::npos) return false;
      std::string ext = name.substr(dot);
      for (auto &c : ext) c = tolower(c);
      
      return ext == ".mp3" || ext == ".m4a" || ext == ".m4b" || ext == ".flac" || 
             ext == ".opus" || ext == ".ogg" || ext == ".wav" || ext == ".wma" || ext == ".ape";
  }

  static DWORD WINAPI AddRootThreadProc(LPVOID param) {
    auto *ctx = (AddRootCtx *)param;
    ctx->self->Log("Thread: started");

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    if (ctx->pl && !ctx->self->m_DiscoveryCancel) {
      // Clear existing TeraBox items first
      IAIMPServiceThreads *threads = nullptr;
      if (SUCCEEDED(ctx->core->QueryInterface(IID_IAIMPServiceThreads, (void **)&threads))) {
          CPlaylistActionTask *clearTask = new CPlaylistActionTask(ctx->pl, ctx->self, 2);
          // Use WAITFOR for clearing to ensure it's done before adding new items
          threads->ExecuteInMainThread(clearTask, 0);
          clearTask->Release();
          
          if (!ctx->self->m_DiscoveryCancel) {
              ctx->self->Log(("Thread: starting discovery walk at " + ctx->path).c_str());
              std::vector<std::pair<std::wstring, TeraBoxFile>> batch;
              ctx->self->AddFilesFromPath(ctx->pl, ctx->path, 0, batch);
              
              if (!batch.empty() && !ctx->self->m_DiscoveryCancel) {
                  ctx->self->SendBatchToMainThread(ctx->pl, std::move(batch));
              }
          }
          threads->Release();
      }
      ctx->self->SaveDiskCache();
      ctx->self->Log("Thread: discovery finished.");
      ctx->pl->Release();
    } else if (ctx->pl) {
      ctx->pl->Release();
    }

    ctx->core->Release();
    ctx->self->Release();
    delete ctx;
    
    CoUninitialize();
    return 0;
  }

  void AddRootToPlaylist(const std::string &path = "/") {
    if (!m_Core || m_Terminated) return;
    
    StopDiscovery();
    m_DiscoveryCancel = false;

    // Trigger auth check/UI
    if (!EnsureAuthorized(true)) return;

    IAIMPServicePlaylistManager *pm = nullptr;
    if (SUCCEEDED(m_Core->QueryInterface(IID_IAIMPServicePlaylistManager, (void **)&pm))) {
      IAIMPPlaylist *pl = nullptr;
      if (SUCCEEDED(pm->GetActivePlaylist(&pl)) && pl) {
        Log(("AddRootToPlaylist: starting background discovery for " + path).c_str());
        
        m_Core->AddRef();
        this->AddRef();
        auto *ctx = new AddRootCtx{m_Core, this, pl, path};
        m_DiscoveryThread = CreateThread(nullptr, 0, AddRootThreadProc, ctx, 0, nullptr);
        if (!m_DiscoveryThread) {
          m_Core->Release();
          this->Release();
          pl->Release();
          delete ctx;
        }
      } 
      pm->Release();
    }
  }

  // Recursively list path in AList and add files to playlist in batches
  void AddFilesFromPath(IAIMPPlaylist *pl, const std::string &path, int depth, std::vector<std::pair<std::wstring, TeraBoxFile>> &batch) {
    if (depth > 25 || m_DiscoveryCancel) return; 

    std::vector<TeraBoxFile> files = m_Client->ListFiles(path);
    
    for (const auto &file : files) {
      if (m_DiscoveryCancel) break;

      std::string fullPath = path;
      if (fullPath.length() > 0 && fullPath.back() != '/') fullPath += "/";
      fullPath += file.name;
      while (fullPath.find("//") != std::string::npos) fullPath.replace(fullPath.find("//"), 2, "/");

      {
          std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
          m_FileCache[fullPath] = file;
      }

      if (file.is_dir) {
        AddFilesFromPath(pl, fullPath, depth + 1, batch);
      } else if (IsAudioFile(file.name)) {
        std::string cleanPath = fullPath;
        if (!cleanPath.empty() && cleanPath[0] == '/') cleanPath = cleanPath.substr(1);
        std::wstring uri = L"terabox:///" + UTF8ToWString(cleanPath);
        batch.push_back({uri, file});
        
        // Every 300 files, send to main thread
        if (batch.size() >= 300) {
            std::vector<std::pair<std::wstring, TeraBoxFile>> toSend = std::move(batch);
            batch.clear();
            SendBatchToMainThread(pl, std::move(toSend));
            // Small Sleep to prevent UI thread starvation and flooding
            Sleep(30);
        }
      }
    }
  }

  void SendBatchToMainThread(IAIMPPlaylist *pl, std::vector<std::pair<std::wstring, TeraBoxFile>> &&batch) {
    IAIMPServiceThreads *threads = nullptr;
    if (SUCCEEDED(m_Core->QueryInterface(IID_IAIMPServiceThreads, (void **)&threads))) {
        CBatchAddTrackTask *task = new CBatchAddTrackTask(m_Core, pl, this, std::move(batch));
        // Use WAITFOR for all main thread tasks to ensure they are processed correctly 
        // before we continue or potentially destroy objects they use
        threads->ExecuteInMainThread(task, 0);
        task->Release();
        threads->Release();
    }
  }


  std::string GetDirectUrl(const std::string &path) {
    std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
    auto it = m_FileCache.find(path);
    if (it == m_FileCache.end()) return "";
    return GetDlink(it->second.fs_id, path);
  }

  std::string RefreshDlinkForPath(const std::string &path) {
    std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
    m_DlinkCache.erase(path);
    auto it = m_FileCache.find(path);
    if (it == m_FileCache.end() || !m_Client) return "";
    std::string dlink = m_Client->GetDownloadLink(it->second.fs_id, true);
    if (!dlink.empty()) {
      m_DlinkCache[path] = { dlink, time(nullptr) };
    }
    return dlink;
  }

  // Helper: get dlink with 30-minute TTL caching
  std::string GetDlink(const std::string &fs_id, const std::string &cachePath) {
    std::lock_guard<std::recursive_mutex> lock(m_CacheMutex);
    time_t now = time(nullptr);
    auto cached = m_DlinkCache.find(cachePath);
    if (cached != m_DlinkCache.end() && !cached->second.url.empty() &&
        (now - cached->second.fetchedAt < DLINK_TTL_SECONDS)) {
      return cached->second.url;
    }

    if (!m_Client || fs_id.empty())
      return "";

    std::string dlink = m_Client->GetDownloadLink(fs_id, false);
    if (!dlink.empty())
      m_DlinkCache[cachePath] = { dlink, now };
    return dlink;
  }

  static void RotateLogIfNeeded(const std::wstring &path, long long maxBytes = 5 * 1024 * 1024) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
      LARGE_INTEGER sz;
      sz.HighPart = fad.nFileSizeHigh;
      sz.LowPart = fad.nFileSizeLow;
      if (sz.QuadPart > maxBytes) {
        std::wstring bak = path + L".old";
        DeleteFileW(bak.c_str());
        MoveFileW(path.c_str(), bak.c_str());
      }
    }
  }

  void Log(const char *msg, bool isDebug = false) {
    if (isDebug && !m_DebugLogging) return;
    std::lock_guard<std::mutex> lock(m_LogMutex);
    std::wstring logPath = GetLogPath();
    RotateLogIfNeeded(logPath);
    FILE *f = nullptr;
    if (_wfopen_s(&f, logPath.c_str(), L"a") == 0 && f) {
      fprintf(f, "%s\n", msg);
      fclose(f);
    }
  }

  void Log(const wchar_t *msg, bool isDebug = false) {
    if (isDebug && !m_DebugLogging) return;
    std::string utf8 = WStringToUTF8(msg);
    Log(utf8.c_str(), false);
  }

  void LogIID(REFIID riid, const char *prefix) {
    if (!m_DebugLogging) return;
    char buf[128];
    sprintf_s(buf, "%s: {%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
              prefix, riid.Data1, riid.Data2, riid.Data3, riid.Data4[0],
              riid.Data4[1], riid.Data4[2], riid.Data4[3], riid.Data4[4],
              riid.Data4[5], riid.Data4[6], riid.Data4[7]);
    Log(buf, true);
  }

  // IUnknown
  virtual HRESULT WINAPI QueryInterface(REFIID riid,
                                        void **ppvObject) override {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;

    LogIID(riid, "QI");

    if (riid == IID_IUnknown) {
      *ppvObject = static_cast<IAIMPExtensionFileSystem *>(this);
    } else if (riid == IID_IAIMPExtensionFileSystem) {
      *ppvObject = static_cast<IAIMPExtensionFileSystem *>(this);
    } else if (riid == IID_IAIMPPropertyList) {
      *ppvObject = static_cast<IAIMPExtensionFileSystem *>(this);
    } else if (riid == IID_IAIMPExtensionFileExpander) {
      *ppvObject = static_cast<IAIMPExtensionFileExpander *>(this);
    } else if (riid == IID_IAIMPFileSystemCommandStreaming) {
      *ppvObject = static_cast<IAIMPFileSystemCommandStreaming *>(this);
    } else if (riid == IID_IAIMPFileSystemCommandFileInfo) {
      *ppvObject = static_cast<IAIMPFileSystemCommandFileInfo *>(this);
    } else if (riid == IID_IAIMPFileSystem) {
      // Very important for AIMP 5.40
      *ppvObject = static_cast<IAIMPExtensionFileSystem *>(this);
    }

    if (*ppvObject) {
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
