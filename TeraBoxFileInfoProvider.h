#pragma once
#include "TeraBoxFileSystem.h"
#include "apiFileManager.h"

class CTeraBoxFileSystem; // Forward declaration

class CTeraBoxFileInfoProvider : public IAIMPExtensionFileInfoProvider {
private:
  LONG m_ReferenceCount;
  CTeraBoxFileSystem *m_FileSystem;
  IAIMPCore *m_Core;

public:
  CTeraBoxFileInfoProvider(IAIMPCore *core, CTeraBoxFileSystem *fs)
      : m_ReferenceCount(1), m_FileSystem(fs), m_Core(core) {
    if (m_FileSystem) m_FileSystem->AddRef();
    if (m_Core) m_Core->AddRef();
  }

  ~CTeraBoxFileInfoProvider() {
    if (m_FileSystem) m_FileSystem->Release();
    if (m_Core) m_Core->Release();
  }

  // IAIMPExtensionFileInfoProvider
  virtual HRESULT WINAPI GetFileInfo(IAIMPString *FileURI,
                                     IAIMPFileInfo *Info) override {
    if (!m_FileSystem) return E_FAIL;
    return m_FileSystem->GetFileInfoInternal(FileURI, Info);
  }

  // IUnknown
  virtual HRESULT WINAPI QueryInterface(REFIID riid,
                                        void **ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;

    if (riid == IID_IUnknown || riid == IID_IAIMPExtensionFileInfoProvider) {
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
