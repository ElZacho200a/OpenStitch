// SPDX-License-Identifier: Apache-2.0
// DLL de vignettes chargée et appelée comme le fait l'Explorateur, sans registre.
#include <windows.h>

#include <objbase.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <wrl/client.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

#include "fixtures.hpp"
#include "openstitch/image/image.hpp"

using namespace thumbnail_fixtures;
using Microsoft::WRL::ComPtr;

namespace {

constexpr CLSID kClsid{
    0x66E00D3F, 0x1688, 0x44BF, {0xB4, 0x9D, 0x1B, 0x6D, 0xFE, 0xE1, 0x5F, 0xB0}};

struct Library {
    HMODULE module{nullptr};
    Library() {
        auto path = std::filesystem::path(OPENSTITCH_THUMBNAIL_DLL).make_preferred();
        // Même recherche des dépendances que COM : le dossier de la DLL.
        module = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        REQUIRE(module != nullptr);
    }
    ~Library() { FreeLibrary(module); }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    template <typename Fn> Fn* get(const char* name) const {
        auto* fn = reinterpret_cast<Fn*>(reinterpret_cast<void*>(GetProcAddress(module, name)));
        REQUIRE(fn != nullptr);
        return fn;
    }
    [[nodiscard]] HRESULT can_unload() const {
        return get<HRESULT STDAPICALLTYPE()>("DllCanUnloadNow")();
    }
    [[nodiscard]] ComPtr<IUnknown> create() const {
        ComPtr<IClassFactory> factory;
        REQUIRE(SUCCEEDED(get<HRESULT STDAPICALLTYPE(REFCLSID, REFIID, void**)>(
            "DllGetClassObject")(kClsid, IID_PPV_ARGS(&factory))));
        ComPtr<IUnknown> object;
        REQUIRE(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&object))));
        return object;
    }
};

struct Picture {
    HRESULT result{E_FAIL};
    image::Image image;
};

Picture thumbnail_of(const Library& dll, IStream* stream, UINT size) {
    const auto object = dll.create();
    ComPtr<IInitializeWithStream> init;
    ComPtr<IThumbnailProvider> provider;
    REQUIRE(SUCCEEDED(object.As(&init)));
    REQUIRE(SUCCEEDED(object.As(&provider)));
    REQUIRE(init->Initialize(stream, STGM_READ) == S_OK);
    CHECK(init->Initialize(stream, STGM_READ) == HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED));
    HBITMAP bitmap = nullptr;
    WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
    Picture out;
    out.result = provider->GetThumbnail(size, &bitmap, &alpha);
    if (FAILED(out.result)) {
        CHECK(bitmap == nullptr);
        return out;
    }
    REQUIRE(bitmap != nullptr);
    CHECK(alpha == WTSAT_RGB);
    DIBSECTION dib{};
    REQUIRE(GetObjectW(bitmap, sizeof(dib), &dib) == sizeof(dib));
    out.image.width = dib.dsBm.bmWidth;
    out.image.height = dib.dsBm.bmHeight;
    const auto* bits = static_cast<const std::uint8_t*>(dib.dsBm.bmBits);
    out.image.rgba.assign(bits, bits + static_cast<std::size_t>(out.image.width) *
                                           static_cast<std::size_t>(out.image.height) * 4);
    for (std::size_t i = 0; i < out.image.rgba.size(); i += 4) {
        std::swap(out.image.rgba[i], out.image.rgba[i + 2]);
    }
    DeleteObject(bitmap);
    return out;
}

ComPtr<IStream> memory_stream(const Bytes& bytes) {
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size())));
    REQUIRE(stream != nullptr);
    return stream;
}

} // namespace

TEST_CASE("dll : DST et OSP donnent un HBITMAP, puis la DLL se decharge") {
    for (int round = 0; round < 3; ++round) {
        const Library dll;
        CHECK(dll.can_unload() == S_OK);
        {
            const auto held = dll.create();
            CHECK(dll.can_unload() == S_FALSE);
        }
        const auto dst = thumbnail_of(dll, memory_stream(machine_bytes("dst")).Get(), 256);
        REQUIRE(dst.result == S_OK);
        CHECK(dst.image.width == 256);
        CHECK(dst.image.height == 256);
        const auto at = [&](int x, int y) {
            return dst.image.rgba.data() + static_cast<std::size_t>(y * 256 + x) * 4;
        };
        CHECK(at(64, 128)[0] > at(64, 128)[2] + 40);   // rouge à gauche
        CHECK(at(192, 128)[2] > at(192, 128)[0] + 40); // bleu à droite
        const auto osp = thumbnail_of(dll, memory_stream(project_bytes()).Get(), 96);
        CHECK(osp.result == S_OK);
        CHECK(osp.image.width == 96);
        CHECK(dll.can_unload() == S_OK);
    }
}

TEST_CASE("dll : le nom du flux donne l'extension (JEF, EXP)") {
    const Library dll;
    for (const std::string format : {"jef", "exp"}) {
        INFO(format);
        const auto path =
            std::filesystem::temp_directory_path() / ("openstitch_vignette_test." + format);
        const auto bytes = machine_bytes(format);
        {
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
        }
        ComPtr<IStream> stream;
        REQUIRE(SUCCEEDED(SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE, 0,
                                                 FALSE, nullptr, &stream)));
        CHECK(thumbnail_of(dll, stream.Get(), 96).result == S_OK);
        stream.Reset();
        std::filesystem::remove(path);
    }
}

TEST_CASE("dll : entrees invalides, HRESULT d'erreur et aucune exception") {
    const Library dll;
    CHECK(FAILED(thumbnail_of(dll, memory_stream(Bytes{'P', 'K', 3, 4}).Get(), 256).result));
    CHECK(FAILED(thumbnail_of(dll, memory_stream(Bytes(2'000, 0xAB)).Get(), 256).result));

    void* out = nullptr;
    const auto get_class =
        dll.get<HRESULT STDAPICALLTYPE(REFCLSID, REFIID, void**)>("DllGetClassObject");
    CHECK(get_class(CLSID_NULL, IID_IClassFactory, &out) == CLASS_E_CLASSNOTAVAILABLE);
    CHECK(out == nullptr);
    ComPtr<IThumbnailProvider> provider;
    REQUIRE(SUCCEEDED(dll.create().As(&provider)));
    HBITMAP bitmap = nullptr;
    WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
    CHECK(provider->GetThumbnail(96, &bitmap, &alpha) == E_UNEXPECTED); // pas initialisé
    CHECK(provider->GetThumbnail(96, nullptr, &alpha) == E_POINTER);
}

// Outil de contrôle, hors suite : vignettes PNG et temps des fichiers d'un dossier.
//   OPENSTITCH_APERCU_ENTREE=<dossier> OPENSTITCH_APERCU_SORTIE=<dossier>
//   test_shell_thumbnails "[.apercu]"
TEST_CASE("dll : vignettes d'un dossier reel", "[.apercu]") {
    const wchar_t* input = _wgetenv(L"OPENSTITCH_APERCU_ENTREE");
    const wchar_t* output = _wgetenv(L"OPENSTITCH_APERCU_SORTIE");
    REQUIRE(input != nullptr);
    REQUIRE(output != nullptr);
    const Library dll;
    for (const auto& entry : std::filesystem::directory_iterator(input)) {
        for (const UINT size : {96U, 256U, 1024U}) {
            ComPtr<IStream> stream;
            REQUIRE(SUCCEEDED(SHCreateStreamOnFileEx(entry.path().c_str(),
                                                     STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE,
                                                     nullptr, &stream)));
            const auto start = std::chrono::steady_clock::now();
            const auto picture = thumbnail_of(dll, stream.Get(), size);
            const std::chrono::duration<double, std::milli> elapsed =
                std::chrono::steady_clock::now() - start;
            std::wcout << size << L";" << elapsed.count() << L";" << std::hex << picture.result
                       << std::dec << L";" << entry.path().filename().wstring() << std::endl;
            if (picture.result != S_OK) {
                continue;
            }
            const auto png = image::encode_png(picture.image);
            REQUIRE(png.has_value());
            const auto name = entry.path().filename().wstring() + L"." + std::to_wstring(size);
            std::ofstream file(std::filesystem::path(output) / (name + L".png"), std::ios::binary);
            file.write(reinterpret_cast<const char*>(png->data()),
                       static_cast<std::streamsize>(png->size()));
        }
    }
}
