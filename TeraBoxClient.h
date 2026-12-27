#pragma once
#include "json.hpp"
#include <ctime>
#include <mutex>
#include <string>
#include <vector>
#include <windows.h>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

using nlohmann::json;

struct TeraBoxFile {
  std::string name;
  std::string path;
  std::string fs_id;
  long long size = 0;
  bool is_dir = false;
};

class TeraBoxClient {
private:
  std::string m_token;
  std::wstring m_userAgent = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AList-Proxy";
  std::mutex m_LogMutex;
  std::mutex m_TokenMutex;
  std::mutex m_StorageMutex;
  std::mutex m_ErrorMutex;

  std::string m_user;
  std::string m_pass;
  int m_port;
  std::string m_downloadApi;
  std::wstring m_logPath;
  bool m_debugLogging = false;

  time_t m_LastLoginTime = 0;
  bool m_IsBlocked = false;
  std::string m_lastError;

  void SetLastError(const std::string &err) {
    std::lock_guard<std::mutex> lock(m_ErrorMutex);
    m_lastError = err;
  }

  void RotateLogIfNeeded() {
    if (m_logPath.empty()) return;
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExW(m_logPath.c_str(), GetFileExInfoStandard, &fad)) {
      LARGE_INTEGER sz;
      sz.HighPart = fad.nFileSizeHigh;
      sz.LowPart = fad.nFileSizeLow;
      if (sz.QuadPart > 5LL * 1024 * 1024) {
        std::wstring bak = m_logPath + L".old";
        DeleteFileW(bak.c_str());
        MoveFileW(m_logPath.c_str(), bak.c_str());
      }
    }
  }

  void Log(const std::string &msg, bool isDebug = false) {
    if (isDebug && !m_debugLogging) return;
    if (m_logPath.empty()) return;
    std::lock_guard<std::mutex> lock(m_LogMutex);
    RotateLogIfNeeded();
    FILE *f = nullptr;
    if (_wfopen_s(&f, m_logPath.c_str(), L"a") == 0 && f) {
      fprintf(f, "%s\n", msg.c_str());
      fclose(f);
    }
  }

  static std::wstring UTF8ToWString(const std::string &str) {
    if (str.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), &out[0], len);
    return out;
  }

  std::string RequestLocal(const std::wstring &path, const std::string &postData,
                           const std::wstring &method = L"POST", DWORD *outStatus = nullptr) {
    if (outStatus) *outStatus = 0;
    std::string response;
    std::string tokenCopy;
    {
      std::lock_guard<std::mutex> lock(m_TokenMutex);
      tokenCopy = m_token;
    }

    HINTERNET hSession = WinHttpOpen(m_userAgent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return response;

    WinHttpSetTimeouts(hSession, 5000, 5000, 10000, 15000);

    HINTERNET hConnect = WinHttpConnect(hSession, L"127.0.0.1", (INTERNET_PORT)m_port, 0);
    if (hConnect) {
      HINTERNET hRequest = WinHttpOpenRequest(hConnect, method.c_str(), path.c_str(), nullptr,
                                              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
      if (hRequest) {
        std::wstring headers = L"Content-Type: application/json\r\n";
        if (!tokenCopy.empty()) {
          headers += L"Authorization: " + UTF8ToWString(tokenCopy) + L"\r\n";
        }

        LPVOID pData = postData.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)postData.c_str();
        DWORD dwLen = postData.empty() ? 0 : (DWORD)postData.size();

        if (WinHttpSendRequest(hRequest, headers.c_str(), -1L, pData, dwLen, dwLen, 0) &&
            WinHttpReceiveResponse(hRequest, nullptr)) {
          if (outStatus) {
            DWORD statusCode = 0;
            DWORD statusSize = sizeof(statusCode);
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize,
                                    WINHTTP_NO_HEADER_INDEX)) {
              *outStatus = statusCode;
            }
          }

          DWORD dwSize = 0;
          do {
            if (WinHttpQueryDataAvailable(hRequest, &dwSize) && dwSize > 0) {
              std::string chunk(dwSize, '\0');
              DWORD dwDownloaded = 0;
              if (WinHttpReadData(hRequest, &chunk[0], dwSize, &dwDownloaded) && dwDownloaded > 0) {
                chunk.resize(dwDownloaded);
                response += chunk;
              }
            }
          } while (dwSize > 0);
        }
        WinHttpCloseHandle(hRequest);
      }
      WinHttpCloseHandle(hConnect);
    }
    WinHttpCloseHandle(hSession);
    return response;
  }

  static json SafeParseJson(const std::string &raw) {
    if (raw.empty()) return json();
    return json::parse(raw, nullptr, false);
  }

public:
  TeraBoxClient(const std::string &user, const std::string &pass, int port,
                const std::string &downloadApi = "crack",
                const std::wstring &logPath = L"", bool debugLogging = false)
      : m_user(user), m_pass(pass), m_port(port),
        m_downloadApi(downloadApi.empty() ? "crack" : downloadApi),
        m_logPath(logPath), m_debugLogging(debugLogging) {}

  void SetDebugLogging(bool enabled) { m_debugLogging = enabled; }

  std::string GetDownloadApi() {
    std::lock_guard<std::mutex> lock(m_StorageMutex);
    return m_downloadApi;
  }

  void SetDownloadApi(const std::string &api) {
    std::lock_guard<std::mutex> lock(m_StorageMutex);
    m_downloadApi = (api == "official") ? "official" : "crack";
  }

  std::string GetLastError() {
    std::lock_guard<std::mutex> lock(m_ErrorMutex);
    return m_lastError;
  }

  bool Login() {
    {
      std::lock_guard<std::mutex> lock(m_TokenMutex);
      if (!m_token.empty()) return true;
      time_t now = time(nullptr);
      if (m_IsBlocked && (now - m_LastLoginTime < 60)) {
        return false;
      }
      m_LastLoginTime = now;
    }

    json payload = { {"username", m_user}, {"password", m_pass} };
    std::string res = RequestLocal(L"/api/auth/login", payload.dump());
    if (res.empty()) {
      SetLastError("AList offline (port " + std::to_string(m_port) + ")");
      return false;
    }

    json j = SafeParseJson(res);
    if (j.is_discarded() || !j.is_object()) {
      SetLastError("AList invalid login response");
      return false;
    }

    int code = j.value("code", 0);
    if (code == 200 && j.contains("data") && j["data"].is_object()) {
      std::string tok = j["data"].value("token", "");
      if (!tok.empty()) {
        std::lock_guard<std::mutex> lock(m_TokenMutex);
        m_token = tok;
        m_IsBlocked = false;
        Log("AList login OK (" + m_user + ")");
        SetLastError("");
        return true;
      }
    }

    std::lock_guard<std::mutex> lock(m_TokenMutex);
    if (code == 429) {
      m_IsBlocked = true;
      SetLastError("AList login rate-limited (429)");
      Log("AList login blocked (429). Cooldown 60s.");
    } else if (code == 400 || code == 401) {
      m_IsBlocked = true;
      SetLastError("AList wrong credentials");
      Log("AList login failed: wrong credentials (" + j.value("message", "") + ")");
    } else {
      SetLastError("AList login failed: " + j.value("message", std::to_string(code)));
    }
    return false;
  }

  bool IsStorageConfigured() {
    if (!Login()) return false;
    std::string res = RequestLocal(L"/api/admin/storage/list?page=1&per_page=100", "", L"GET");
    json j = SafeParseJson(res);
    if (j.is_discarded() || j.value("code", 0) != 200) return false;
    if (!j.contains("data") || !j["data"].contains("content") || !j["data"]["content"].is_array())
      return false;

    for (const auto &item : j["data"]["content"]) {
      if (item.value("mount_path", "") == "/terabox") {
        return item.value("status", "") == "work";
      }
    }
    return false;
  }

  bool ApplyDownloadApiToExisting(const std::string &api) {
    std::lock_guard<std::mutex> lock(m_StorageMutex);
    m_downloadApi = (api == "official") ? "official" : "crack";
    if (!Login()) return false;

    std::string listRes = RequestLocal(L"/api/admin/storage/list?page=1&per_page=100", "", L"GET");
    json j = SafeParseJson(listRes);
    if (j.is_discarded() || j.value("code", 0) != 200) return false;
    if (!j.contains("data") || !j["data"].contains("content") || !j["data"]["content"].is_array())
      return false;

    for (auto item : j["data"]["content"]) {
      if (item.value("mount_path", "") == "/terabox") {
        std::string addStr = item.value("addition", "{}");
        json addJson = SafeParseJson(addStr);
        if (addJson.is_discarded() || !addJson.is_object()) addJson = json::object();
        addJson["download_api"] = m_downloadApi;
        item["addition"] = addJson.dump();

        std::string res = RequestLocal(L"/api/admin/storage/update", item.dump());
        json rj = SafeParseJson(res);
        bool ok = !rj.is_discarded() && rj.value("code", 0) == 200;
        Log("ApplyDownloadApi(" + m_downloadApi + "): " + (ok ? "OK" : res));
        return ok;
      }
    }
    return false;
  }

  bool CreateStorage(const std::string &cookies) {
    std::lock_guard<std::mutex> lock(m_StorageMutex);
    if (!Login()) {
      Log("CreateStorage: no token");
      return false;
    }

    int existingId = -1;
    std::string existingDriver;

    std::string listRes = RequestLocal(L"/api/admin/storage/list?page=1&per_page=100", "", L"GET");
    json lj = SafeParseJson(listRes);
    if (!lj.is_discarded() && lj.value("code", 0) == 200 &&
        lj.contains("data") && lj["data"].contains("content") && lj["data"]["content"].is_array()) {
      for (const auto &item : lj["data"]["content"]) {
        if (item.value("mount_path", "") == "/terabox") {
          existingId = item.value("id", -1);
          existingDriver = item.value("driver", "");
          break;
        }
      }
    }

    json internalConfig = {
      {"cookie", cookies},
      {"root_folder_path", "/"},
      {"download_api", m_downloadApi}
    };

    auto buildPayload = [&](int id) {
      json p = {
        {"mount_path", "/terabox"},
        {"order", 0},
        {"driver", "Terabox"},
        {"cache_expiration", 30},
        {"status", "work"},
        {"remark", "AIMP Sync"},
        {"addition", internalConfig.dump()}
      };
      if (id != -1) p["id"] = id;
      return p.dump();
    };

    if (existingId != -1 && (existingDriver == "Terabox" || existingDriver == "TeraBox")) {
      Log("Updating AList storage ID: " + std::to_string(existingId));
      std::string res = RequestLocal(L"/api/admin/storage/update", buildPayload(existingId));
      json rj = SafeParseJson(res);
      if (!rj.is_discarded() && rj.value("code", 0) == 200) return true;

      Log("Update failed, deleting and recreating storage...");
      json delPayload = { {"id", existingId} };
      RequestLocal(L"/api/admin/storage/delete", delPayload.dump());
      Sleep(400);
    }

    Log("Creating AList storage...");
    std::string res = RequestLocal(L"/api/admin/storage/create", buildPayload(-1));
    json rj = SafeParseJson(res);
    bool ok = !rj.is_discarded() && rj.value("code", 0) == 200;
    if (!ok) {
      SetLastError("AList storage create failed");
      Log("CreateStorage FAILED: " + res);
    }
    return ok;
  }

  std::vector<TeraBoxFile> ListFiles(const std::string &dir = "/") {
    std::vector<TeraBoxFile> files;
    if (!Login()) return files;

    std::string targetDir = dir;
    if (targetDir.empty() || targetDir == "/") targetDir = "/terabox";
    else if (targetDir.find("/terabox") != 0 && targetDir[0] == '/') targetDir = "/terabox" + targetDir;
    else if (targetDir.find("/terabox") != 0) targetDir = "/terabox/" + targetDir;

    int page = 1;
    const int perPage = 200;
    bool hasMore = true;

    while (hasMore) {
      json payload = {
        {"path", targetDir},
        {"page", page},
        {"per_page", perPage},
        {"refresh", false}
      };
      std::string raw = RequestLocal(L"/api/fs/list", payload.dump());
      if (raw.empty()) break;

      json j = SafeParseJson(raw);
      if (j.is_discarded() || j.value("code", 0) != 200) {
        std::string msg = j.is_discarded() ? "invalid JSON" : j.value("message", "");
        SetLastError("ListFiles failed: " + msg);
        Log("ListFiles ERROR (" + targetDir + "): " + msg);
        break;
      }

      if (!j.contains("data") || !j["data"].contains("content") || !j["data"]["content"].is_array()) {
        break;
      }

      size_t before = files.size();
      for (const auto &item : j["data"]["content"]) {
        std::string name = item.value("name", "");
        if (name.empty()) continue;

        TeraBoxFile file;
        file.name = name;
        file.path = targetDir;
        if (file.path.empty() || file.path.back() != '/') file.path += "/";
        file.path += file.name;
        file.fs_id = (file.path.find("/terabox") == 0) ? file.path : ("/terabox" + file.path);
        file.size = item.value("size", 0LL);
        file.is_dir = item.value("is_dir", false);
        files.push_back(file);
      }

      hasMore = j["data"].value("has_more", false);
      if (files.size() == before) hasMore = false;
      page++;
    }

    Log("ListFiles " + targetDir + ": " + std::to_string(files.size()) + " items", true);
    return files;
  }

  bool GetFileInfoByPath(const std::string &path, TeraBoxFile &file) {
    if (!Login()) return false;

    std::string targetPath = path;
    if (targetPath.find("/terabox") != 0 && !targetPath.empty() && targetPath[0] == '/')
      targetPath = "/terabox" + targetPath;
    else if (targetPath.find("/terabox") != 0)
      targetPath = "/terabox/" + targetPath;

    json payload = { {"path", targetPath} };
    std::string raw = RequestLocal(L"/api/fs/get", payload.dump());
    json j = SafeParseJson(raw);
    if (j.is_discarded() || j.value("code", 0) != 200 || !j.contains("data") || !j["data"].is_object()) {
      std::string msg = j.is_discarded() ? "AList offline/invalid JSON" : j.value("message", "error");
      SetLastError(msg);
      Log("GetFileInfoByPath FAILED (" + targetPath + "): " + msg);
      return false;
    }

    const auto &d = j["data"];
    file.name = d.value("name", "");
    file.path = targetPath;
    file.fs_id = targetPath;
    file.size = d.value("size", 0LL);
    file.is_dir = d.value("is_dir", false);
    return !file.name.empty();
  }

  std::string GetDownloadLink(const std::string &fs_id, bool forceRefresh = false) {
    if (!Login()) return "";

    std::string targetPath = fs_id;
    if (targetPath.find("/terabox") != 0) {
      if (targetPath.empty() || targetPath[0] != '/') targetPath = "/terabox/" + targetPath;
      else targetPath = "/terabox" + targetPath;
    }

    std::string lastMsg;
    for (int retry = 0; retry < 3; ++retry) {
      bool useRefresh = forceRefresh || (retry >= 1);
      json payload = { {"path", targetPath}, {"refresh", useRefresh} };
      std::string raw = RequestLocal(L"/api/fs/get", payload.dump());
      json j = SafeParseJson(raw);

      if (!j.is_discarded() && j.value("code", 0) == 200 &&
          j.contains("data") && j["data"].is_object()) {
        std::string dlink = j["data"].value("raw_url", "");
        if (!dlink.empty()) {
          SetLastError("");
          return dlink;
        }
      }

      lastMsg = j.is_discarded() ? "AList offline/invalid JSON" : j.value("message", "no raw_url");
      Log("GetDownloadLink retry " + std::to_string(retry + 1) +
          (useRefresh ? " (refresh)" : "") + " failed: " + lastMsg);
      Sleep(600);
    }

    SetLastError(lastMsg);
    return "";
  }

  bool DownloadRange(const std::string &url, long long start, long long length,
                     unsigned char *buffer, unsigned int &downloaded, DWORD &httpStatus) {
    bool success = false;
    downloaded = 0;
    httpStatus = 0;

    URL_COMPONENTS urlComp = {sizeof(URL_COMPONENTS)};
    urlComp.dwHostNameLength = (DWORD)-1;
    urlComp.dwUrlPathLength = (DWORD)-1;
    urlComp.dwExtraInfoLength = (DWORD)-1;

    std::wstring wUrl = UTF8ToWString(url);
    if (!WinHttpCrackUrl(wUrl.c_str(), (DWORD)wUrl.length(), 0, &urlComp)) {
      SetLastError("Invalid download URL");
      Log("WinHttpCrackUrl FAILED");
      return false;
    }

    std::wstring host(urlComp.lpszHostName, urlComp.dwHostNameLength);
    std::wstring path(urlComp.lpszUrlPath, urlComp.dwUrlPathLength + urlComp.dwExtraInfoLength);

    HINTERNET hSession = WinHttpOpen(m_userAgent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    WinHttpSetTimeouts(hSession, 5000, 10000, 10000, 30000);
    DWORD dwOption = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &dwOption, sizeof(dwOption));

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), urlComp.nPort, 0);
    if (hConnect) {
      DWORD flags = (urlComp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
      HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr,
                                              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
      if (hRequest) {
        wchar_t rangeHeader[128];
        swprintf_s(rangeHeader, L"Range: bytes=%lld-%lld", start, start + length - 1);
        WinHttpAddRequestHeaders(hRequest, rangeHeader, -1L, WINHTTP_ADDREQ_FLAG_ADD);

        if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                               WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hRequest, nullptr)) {
          DWORD statusSize = sizeof(httpStatus);
          WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                              WINHTTP_HEADER_NAME_BY_INDEX, &httpStatus, &statusSize,
                              WINHTTP_NO_HEADER_INDEX);

          if (httpStatus == 200 || httpStatus == 206) {
            DWORD dwSize = 0;
            DWORD dwDownloaded = 0;
            DWORD totalRead = 0;
            while (totalRead < (DWORD)length) {
              if (!WinHttpQueryDataAvailable(hRequest, &dwSize) || dwSize == 0) break;
              DWORD toRead = (DWORD)min((long long)(length - totalRead), (long long)dwSize);
              if (!WinHttpReadData(hRequest, buffer + totalRead, toRead, &dwDownloaded) || dwDownloaded == 0)
                break;
              totalRead += dwDownloaded;
              success = true;
            }
            downloaded = totalRead;
          } else {
            SetLastError("HTTP " + std::to_string(httpStatus) + " from TeraBox CDN");
            Log("DownloadRange HTTP error: " + std::to_string(httpStatus));
          }
        }
        WinHttpCloseHandle(hRequest);
      }
      WinHttpCloseHandle(hConnect);
    }
    WinHttpCloseHandle(hSession);
    return success;
  }
};
