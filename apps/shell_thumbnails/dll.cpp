// SPDX-License-Identifier: Apache-2.0
// Fournisseur de vignettes de l'Explorateur Windows (IThumbnailProvider). Enveloppe COM seulement :
// lecture bornée du flux, conversion en HBITMAP. Le dessin est dans thumbnail.cpp.
//
// Le flux (IInitializeWithStream, et non un chemin) permet à Windows de charger cette DLL dans un
// processus isolé (dllhost.exe) : un défaut ici ne touche pas l'Explorateur. Aucune exception ne
// sort de la DLL ; en cas d'échec, l'Explorateur garde l'icône normale.
#include <windows.h>

#include <objbase.h>
#include <shlwapi.h>
#include <thumbcache.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <string>
#include <vector>

#include "thumbnail.hpp"

namespace {

namespace st = openstitch::shell_thumbnails;

// {66E00D3F-1688-44BF-B49D-1B6DFEE15FB0} : FIXE, inscrit au registre par installer.iss.
constexpr CLSID kClsid{
    0x66E00D3F, 0x1688, 0x44BF, {0xB4, 0x9D, 0x1B, 0x6D, 0xFE, 0xE1, 0x5F, 0xB0}};

// Objets vivants et verrous de fabrique : la DLL n'est déchargeable qu'à zéro.
std::atomic<long> g_live{0};

template <typename T> void release(T*& pointer) {
    if (pointer != nullptr) {
        pointer->Release();
        pointer = nullptr;
    }
}

// Nom du fichier derrière le flux, en UTF-8 ; vide si le flux ne le connaît pas.
std::string stream_name(IStream& stream) {
    STATSTG stat{};
    if (FAILED(stream.Stat(&stat, STATFLAG_DEFAULT)) || stat.pwcsName == nullptr) {
        return {};
    }
    std::string name;
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, stat.pwcsName, -1, nullptr, 0, nullptr, nullptr);
    if (length > 1) {
        name.resize(static_cast<std::size_t>(length));
        WideCharToMultiByte(CP_UTF8, 0, stat.pwcsName, -1, name.data(), length, nullptr, nullptr);
        name.pop_back(); // zéro final
    }
    CoTaskMemFree(stat.pwcsName);
    return name;
}

// Lit tout le flux par blocs : la taille annoncée n'est jamais crue, seulement les octets reçus.
HRESULT read_stream(IStream& stream, std::vector<std::uint8_t>& bytes) {
    const HRESULT sought = stream.Seek({}, STREAM_SEEK_SET, nullptr);
    if (FAILED(sought)) {
        return sought;
    }
    constexpr std::size_t kChunk = std::size_t{1024} * 1024;
    for (;;) {
        const std::size_t old = bytes.size();
        if (old > st::kMaxProjectBytes) {
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        }
        bytes.resize(old + kChunk);
        ULONG got = 0;
        const HRESULT read = stream.Read(bytes.data() + old, static_cast<ULONG>(kChunk), &got);
        bytes.resize(old + std::min<std::size_t>(got, kChunk));
        if (FAILED(read)) {
            return read;
        }
        if (got == 0) {
            return S_OK;
        }
    }
}

HBITMAP make_bitmap(const st::Thumbnail& image) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = image.size;
    info.bmiHeader.biHeight = -image.size; // lignes de haut en bas
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap == nullptr || bits == nullptr) {
        return nullptr;
    }
    auto* out = static_cast<std::uint8_t*>(bits);
    for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4) {
        out[i] = image.rgba[i + 2];
        out[i + 1] = image.rgba[i + 1];
        out[i + 2] = image.rgba[i];
        out[i + 3] = 255;
    }
    return bitmap;
}

class ThumbnailProvider final : public IInitializeWithStream, public IThumbnailProvider {
public:
    ThumbnailProvider() { ++g_live; }
    ThumbnailProvider(const ThumbnailProvider&) = delete;
    ThumbnailProvider& operator=(const ThumbnailProvider&) = delete;

    IFACEMETHODIMP QueryInterface(REFIID iid, void** out) override {
        static const QITAB table[] = {
            QITABENT(ThumbnailProvider, IInitializeWithStream),
            QITABENT(ThumbnailProvider, IThumbnailProvider),
            {},
        };
        return QISearch(this, table, iid, out);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++references_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        const ULONG left = --references_;
        if (left == 0) {
            delete this;
        }
        return left;
    }

    IFACEMETHODIMP Initialize(IStream* stream, DWORD /*mode*/) override {
        if (stream == nullptr) {
            return E_INVALIDARG;
        }
        if (stream_ != nullptr) {
            return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        }
        stream_ = stream;
        stream_->AddRef();
        return S_OK;
    }

    IFACEMETHODIMP GetThumbnail(UINT size, HBITMAP* bitmap, WTS_ALPHATYPE* alpha) override {
        if (bitmap == nullptr || alpha == nullptr) {
            return E_POINTER;
        }
        *bitmap = nullptr;
        *alpha = WTSAT_UNKNOWN;
        if (stream_ == nullptr) {
            return E_UNEXPECTED;
        }
        try {
            std::vector<std::uint8_t> bytes;
            if (const HRESULT read = read_stream(*stream_, bytes); FAILED(read)) {
                return read;
            }
            const auto image = st::render_thumbnail(
                bytes, stream_name(*stream_), static_cast<int>(std::min<UINT>(size, st::kMaxSize)));
            if (!image) {
                return E_FAIL;
            }
            *bitmap = make_bitmap(*image);
            if (*bitmap == nullptr) {
                return E_OUTOFMEMORY;
            }
            *alpha = WTSAT_RGB;
            return S_OK;
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (...) {
            return E_FAIL;
        }
    }

private:
    ~ThumbnailProvider() {
        release(stream_);
        --g_live;
    }

    std::atomic<ULONG> references_{1};
    IStream* stream_{nullptr};
};

// Fabrique sans état : une instance statique, jamais détruite, dont les références ne comptent pas.
class Factory final : public IClassFactory {
public:
    IFACEMETHODIMP QueryInterface(REFIID iid, void** out) override {
        static const QITAB table[] = {QITABENT(Factory, IClassFactory), {}};
        return QISearch(this, table, iid, out);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(++g_live); }
    IFACEMETHODIMP_(ULONG) Release() override { return static_cast<ULONG>(--g_live); }

    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        if (outer != nullptr) {
            return CLASS_E_NOAGGREGATION;
        }
        auto* provider = new (std::nothrow) ThumbnailProvider;
        if (provider == nullptr) {
            return E_OUTOFMEMORY;
        }
        const HRESULT result = provider->QueryInterface(iid, out);
        provider->Release();
        return result;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override {
        g_live += lock != FALSE ? 1 : -1;
        return S_OK;
    }
};

Factory g_factory;

} // namespace

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    if (out == nullptr) {
        return E_POINTER;
    }
    *out = nullptr;
    return clsid == kClsid ? g_factory.QueryInterface(iid, out) : CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() {
    return g_live == 0 ? S_OK : S_FALSE;
}
