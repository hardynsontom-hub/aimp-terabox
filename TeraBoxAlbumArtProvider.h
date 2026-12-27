#pragma once
#include "TeraBoxFileSystem.h"
#include "apiAlbumArt.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

class CTeraBoxAlbumArtProvider : public IAIMPExtensionAlbumArtProvider {
private:
    LONG m_ReferenceCount;
    CTeraBoxFileSystem *m_FileSystem;
    IAIMPCore *m_Core;
    std::mutex m_CoverMutex;
    std::map<std::string, std::vector<unsigned char>> m_FolderCoverCache;
    std::map<std::string, std::vector<unsigned char>> m_TrackCoverCache;
    std::set<std::string> m_MissingFolders;
    std::set<std::string> m_MissingTracks;

    HRESULT MakeImageFromBytes(const std::vector<unsigned char> &bytes, IAIMPImageContainer **Image) {
        if (bytes.empty()) return E_FAIL;
        if (SUCCEEDED(m_Core->CreateObject(IID_IAIMPImageContainer, (void**)Image))) {
            LongWord size = (LongWord)bytes.size();
            if (SUCCEEDED((*Image)->SetDataSize(size))) {
                memcpy((*Image)->GetData(), bytes.data(), size);
                return S_OK;
            }
            (*Image)->Release();
            *Image = nullptr;
        }
        return E_FAIL;
    }

    static uint32_t ReadBE32(const unsigned char *p) {
        return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
    }

    static uint32_t ReadLE32(const unsigned char *p) {
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    }

    static uint32_t ReadSynchsafe32(const unsigned char *p) {
        return ((uint32_t)(p[0] & 0x7F) << 21) | ((uint32_t)(p[1] & 0x7F) << 14) |
               ((uint32_t)(p[2] & 0x7F) << 7) | (uint32_t)(p[3] & 0x7F);
    }

    static bool Base64Decode(const char *in, size_t len, std::vector<unsigned char> &out) {
        static const int T[256] = {
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
            52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
            -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
            15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
            -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
            41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
        };
        out.clear();
        out.reserve((len * 3) / 4);
        int val = 0, valb = -8;
        for (size_t i = 0; i < len; ++i) {
            unsigned char c = (unsigned char)in[i];
            if (c == '=') break;
            int d = T[c];
            if (d == -1) continue;
            val = (val << 6) + d;
            valb += 6;
            if (valb >= 0) {
                out.push_back((unsigned char)((val >> valb) & 0xFF));
                valb -= 8;
            }
        }
        return !out.empty();
    }

    static bool ParseFlacPictureBlock(const unsigned char *data, size_t size, std::vector<unsigned char> &out) {
        if (size < 32) return false;
        size_t pos = 4; // skip picture type
        if (pos + 4 > size) return false;
        uint32_t mimeLen = ReadBE32(data + pos); pos += 4;
        if (pos + mimeLen + 4 > size) return false;
        pos += mimeLen;
        uint32_t descLen = ReadBE32(data + pos); pos += 4;
        if (pos + descLen + 20 > size) return false;
        pos += descLen + 16; // skip w, h, depth, colors
        uint32_t imgLen = ReadBE32(data + pos); pos += 4;
        if (imgLen == 0 || pos + imgLen > size) return false;
        out.assign(data + pos, data + pos + imgLen);
        return true;
    }

    static bool ExtractFromFlac(const std::vector<unsigned char> &buf, std::vector<unsigned char> &out) {
        if (buf.size() < 8 || memcmp(buf.data(), "fLaC", 4) != 0) return false;
        size_t pos = 4;
        while (pos + 4 <= buf.size()) {
            unsigned char hdr = buf[pos];
            bool isLast = (hdr & 0x80) != 0;
            unsigned char type = hdr & 0x7F;
            uint32_t len = ((uint32_t)buf[pos + 1] << 16) | ((uint32_t)buf[pos + 2] << 8) | (uint32_t)buf[pos + 3];
            pos += 4;
            if (pos + len > buf.size()) return false;
            if (type == 6 && ParseFlacPictureBlock(buf.data() + pos, len, out)) return true;
            pos += len;
            if (isLast) break;
        }
        return false;
    }

    static bool ExtractFromVorbisComments(const unsigned char *data, size_t size, std::vector<unsigned char> &out) {
        size_t pos = 0;
        if (pos + 4 > size) return false;
        uint32_t vendorLen = ReadLE32(data + pos); pos += 4;
        if (pos + vendorLen + 4 > size) return false;
        pos += vendorLen;
        uint32_t count = ReadLE32(data + pos); pos += 4;

        const char *key = "METADATA_BLOCK_PICTURE=";
        const size_t keyLen = 23;
        for (uint32_t i = 0; i < count; ++i) {
            if (pos + 4 > size) break;
            uint32_t len = ReadLE32(data + pos); pos += 4;
            if (pos + len > size) break;
            if (len > keyLen && _strnicmp((const char *)(data + pos), key, keyLen) == 0) {
                std::vector<unsigned char> decoded;
                if (Base64Decode((const char *)(data + pos + keyLen), len - keyLen, decoded)) {
                    if (ParseFlacPictureBlock(decoded.data(), decoded.size(), out)) return true;
                }
            }
            pos += len;
        }
        return false;
    }

    static bool ExtractFromOgg(const std::vector<unsigned char> &buf, std::vector<unsigned char> &out) {
        if (buf.size() < 32 || memcmp(buf.data(), "OggS", 4) != 0) return false;
        std::vector<unsigned char> packet;
        size_t pos = 0;
        while (pos + 27 <= buf.size()) {
            if (memcmp(buf.data() + pos, "OggS", 4) != 0) break;
            unsigned char nSeg = buf[pos + 26];
            if (pos + 27 + nSeg > buf.size()) break;
            size_t dataPos = pos + 27 + nSeg;
            for (unsigned int s = 0; s < nSeg; ++s) {
                unsigned char segLen = buf[pos + 27 + s];
                if (dataPos + segLen > buf.size()) return false;
                packet.insert(packet.end(), buf.begin() + dataPos, buf.begin() + dataPos + segLen);
                dataPos += segLen;
                if (segLen < 255) {
                    if (packet.size() > 8 && memcmp(packet.data(), "OpusTags", 8) == 0) {
                        if (ExtractFromVorbisComments(packet.data() + 8, packet.size() - 8, out)) return true;
                        return false;
                    }
                    if (packet.size() > 7 && packet[0] == 3 && memcmp(packet.data() + 1, "vorbis", 6) == 0) {
                        if (ExtractFromVorbisComments(packet.data() + 7, packet.size() - 7, out)) return true;
                        return false;
                    }
                    packet.clear();
                }
            }
            pos = dataPos;
        }
        return false;
    }

    static bool ExtractFromID3v2(const std::vector<unsigned char> &buf, std::vector<unsigned char> &out) {
        if (buf.size() < 10 || memcmp(buf.data(), "ID3", 3) != 0) return false;
        unsigned char ver = buf[3];
        if (ver < 3 || ver > 4) return false;
        uint32_t tagSize = ReadSynchsafe32(buf.data() + 6);
        size_t end = min(buf.size(), (size_t)10 + tagSize);
        size_t pos = 10;
        if (buf[5] & 0x40) {
            if (pos + 4 > end) return false;
            uint32_t extSize = (ver == 4) ? ReadSynchsafe32(buf.data() + pos) : ReadBE32(buf.data() + pos);
            pos += extSize;
        }

        while (pos + 10 <= end) {
            if (buf[pos] == 0) break;
            bool isApic = (memcmp(buf.data() + pos, "APIC", 4) == 0);
            uint32_t fSize = (ver == 4) ? ReadSynchsafe32(buf.data() + pos + 4) : ReadBE32(buf.data() + pos + 4);
            pos += 10;
            if (fSize == 0 || pos + fSize > end) break;
            if (isApic && fSize > 4) {
                const unsigned char *f = buf.data() + pos;
                unsigned char enc = f[0];
                size_t i = 1;
                while (i < fSize && f[i] != 0) ++i; // MIME
                if (i + 2 < fSize) {
                    i += 2; // skip null + picture type
                    if (enc == 1 || enc == 2) {
                        while (i + 1 < fSize && !(f[i] == 0 && f[i + 1] == 0)) i += 2;
                        i += 2;
                    } else {
                        while (i < fSize && f[i] != 0) ++i;
                        ++i;
                    }
                    if (i < fSize) {
                        out.assign(f + i, f + fSize);
                        return !out.empty();
                    }
                }
            }
            pos += fSize;
        }
        return false;
    }

    static bool ExtractEmbeddedCover(const std::vector<unsigned char> &header, std::vector<unsigned char> &out) {
        if (ExtractFromOgg(header, out)) return true;
        if (ExtractFromFlac(header, out)) return true;
        if (ExtractFromID3v2(header, out)) return true;
        return false;
    }

    static bool IsCoverExt(const std::string &path) {
        size_t dot = path.find_last_of('.');
        if (dot == std::string::npos) return false;
        std::string ext = path.substr(dot);
        for (auto &c : ext) c = (char)tolower((unsigned char)c);
        return ext == ".opus" || ext == ".ogg" || ext == ".flac" || ext == ".mp3";
    }

public:
    CTeraBoxAlbumArtProvider(IAIMPCore *core, CTeraBoxFileSystem *fs)
        : m_ReferenceCount(1), m_Core(core), m_FileSystem(fs) {
        m_Core->AddRef();
        m_FileSystem->AddRef();
    }

    virtual ~CTeraBoxAlbumArtProvider() {
        m_Core->Release();
        m_FileSystem->Release();
    }

    // IAIMPExtensionAlbumArtProvider
    virtual HRESULT WINAPI Get(IAIMPString *FileURI, IAIMPString *Artist,
        IAIMPString *Album, IAIMPPropertyList *Options,
        IAIMPImageContainer **Image) override {

        if (!m_FileSystem->IsAuthorized() || !FileURI || !Image) return E_FAIL;

        TChar* uriData = FileURI->GetData();
        if (!uriData) return E_FAIL;
        std::wstring wUri = uriData;
        if (wUri.find(L"terabox://") != 0) return E_FAIL;

        std::string path = m_FileSystem->ParseTeraBoxPath(wUri);
        if (path.empty()) return E_FAIL;

        // 1. Check per-track embedded cover cache
        {
            std::lock_guard<std::mutex> lock(m_CoverMutex);
            auto it = m_TrackCoverCache.find(path);
            if (it != m_TrackCoverCache.end()) {
                return MakeImageFromBytes(it->second, Image);
            }
        }

        size_t lastSlash = path.find_last_of('/');
        if (lastSlash == std::string::npos) return E_FAIL;
        std::string folder = (lastSlash == 0) ? "/" : path.substr(0, lastSlash);

        // 2. Check external folder cover cache
        bool folderChecked = false;
        {
            std::lock_guard<std::mutex> lock(m_CoverMutex);
            auto it = m_FolderCoverCache.find(folder);
            if (it != m_FolderCoverCache.end()) {
                return MakeImageFromBytes(it->second, Image);
            }
            folderChecked = (m_MissingFolders.find(folder) != m_MissingFolders.end());
        }

        if (!folderChecked) {
            const char* coverNames[] = { "cover.jpg", "folder.jpg", "cover.png", "folder.png", "front.jpg" };
            for (const char* name : coverNames) {
                std::string coverPath = folder;
                if (coverPath.back() != '/') coverPath += "/";
                coverPath += name;

                IAIMPStream* stream = nullptr;
                if (SUCCEEDED(m_FileSystem->CreateStreamInternal(coverPath, &stream)) && stream) {
                    INT64 sz = stream->GetSize();
                    if (sz > 0 && sz <= 10 * 1024 * 1024) {
                        std::vector<unsigned char> bytes((size_t)sz);
                        stream->Seek(0, 0);
                        int read = stream->Read(bytes.data(), (unsigned int)sz);
                        stream->Release();
                        if (read > 0) {
                            bytes.resize((size_t)read);
                            std::lock_guard<std::mutex> lock(m_CoverMutex);
                            m_FolderCoverCache[folder] = bytes;
                            return MakeImageFromBytes(bytes, Image);
                        }
                    } else {
                        stream->Release();
                    }
                }
            }
            std::lock_guard<std::mutex> lock(m_CoverMutex);
            m_MissingFolders.insert(folder);
        }

        // 3. Extract embedded cover art from audio header (first 2 MB)
        if (IsCoverExt(path)) {
            bool trackMissing = false;
            {
                std::lock_guard<std::mutex> lock(m_CoverMutex);
                trackMissing = (m_MissingTracks.find(path) != m_MissingTracks.end());
            }
            if (!trackMissing) {
                IAIMPStream *stream = nullptr;
                if (SUCCEEDED(m_FileSystem->CreateStreamInternal(path, &stream)) && stream) {
                    INT64 toRead = min((INT64)(2 * 1024 * 1024), stream->GetSize());
                    if (toRead > 64) {
                        std::vector<unsigned char> header((size_t)toRead);
                        stream->Seek(0, 0);
                        int got = stream->Read(header.data(), (unsigned int)toRead);
                        stream->Release();
                        if (got > 64) {
                            header.resize((size_t)got);
                            std::vector<unsigned char> cover;
                            if (ExtractEmbeddedCover(header, cover)) {
                                std::lock_guard<std::mutex> lock(m_CoverMutex);
                                m_TrackCoverCache[path] = cover;
                                m_FolderCoverCache[folder] = cover;
                                return MakeImageFromBytes(cover, Image);
                            }
                        }
                    } else {
                        stream->Release();
                    }
                }
                std::lock_guard<std::mutex> lock(m_CoverMutex);
                m_MissingTracks.insert(path);
            }
        }

        return E_FAIL;
    }

    virtual LongWord WINAPI GetCategory() override {
        return AIMP_ALBUMART_PROVIDER_CATEGORY_TAGS;
    }

    // IUnknown
    virtual HRESULT WINAPI QueryInterface(REFIID riid, void **ppvObject) override {
        if (!ppvObject) return E_POINTER;
        *ppvObject = nullptr;
        if (riid == IID_IUnknown || riid == IID_IAIMPExtensionAlbumArtProvider) {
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
