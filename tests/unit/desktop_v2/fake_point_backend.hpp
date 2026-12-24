// SPDX-License-Identifier: Apache-2.0
#pragma once

// Faux backend IA « point » (SEG-ENTITY-01 L7) pour les tests du desktop, sans processus : il parle
// le protocole openstitch.ai.backend/1 et répond à une invite `point` par TROIS masques carrés
// emboîtés centrés sur le premier clic (rayons 3, 8 et 20 px), comme les trois candidats de SAM 2.
// Confiances 0,70 / 0,95 / 0,80 : la proposition suggérée est celle du milieu.

#include <algorithm>
#include <chrono>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "openstitch/ai_segmentation/backend_registry.hpp"
#include "openstitch/ai_segmentation/backend_session.hpp"
#include "openstitch/image/image.hpp"

namespace openstitch::test_support {

class FakePointTransport final : public ai_segmentation::ITransport {
public:
    // `crashes` : nombre de `predict` à faire échouer par un arrêt brutal du worker (partagé).
    // `drawing` : JSON ajouté au résultat (dessin SVG, fidélité) ; il répond alors aussi sans clic.
    explicit FakePointTransport(std::shared_ptr<int> crashes = std::make_shared<int>(0),
                                std::string drawing = {})
        : crashes_(std::move(crashes)), drawing_(std::move(drawing)) {
        push(
            R"({"type":"hello","protocol":"openstitch.ai.backend/1","backend_id":"fake","pid":1})");
    }
    ai_segmentation::AiResult<void> write_line(std::string_view line) override {
        respond(std::string(line));
        return {};
    }
    ai_segmentation::AiResult<std::optional<std::string>>
    read_line(std::chrono::milliseconds timeout) override {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (true) {
            {
                std::lock_guard lock(mutex_);
                if (!out_.empty()) {
                    auto l = std::move(out_.front());
                    out_.pop_front();
                    return std::optional<std::string>(std::move(l));
                }
                if (closed_) {
                    return std::unexpected(ai_segmentation::AiError{
                        ai_segmentation::AiErrorCode::WorkerCrashed, "fermé", ""});
                }
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                return std::optional<std::string>{};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    void terminate() override {
        std::lock_guard lock(mutex_);
        closed_ = true;
    }

private:
    static std::string field(const std::string& req, const std::string& key) {
        const auto start = req.find("\"" + key + "\":\"");
        if (start == std::string::npos) {
            return {};
        }
        const auto from = start + key.size() + 4;
        return req.substr(from, req.find('"', from) - from);
    }
    void push(std::string line) {
        std::lock_guard lock(mutex_);
        out_.push_back(std::move(line));
    }
    void respond(const std::string& req) {
        const std::string id = field(req, "id");
        if (req.find("\"type\":\"capabilities\"") != std::string::npos) {
            push(
                R"({"id":")" + id +
                R"(","type":"capabilities","backend":{"backend_id":"fake","backend_revision":"1","display_name":"Faux SAM","model_id":"fake","model_hash":null,"prompts":["point","automatic"],"devices":["cpu"],"license_code":"Apache-2.0","license_weights":"Apache-2.0","experimental":true}})");
        } else if (req.find("\"type\":\"health\"") != std::string::npos) {
            push(R"({"id":")" + id + R"(","type":"health","state":"ready","detail":""})");
        } else if (req.find("\"type\":\"predict\"") != std::string::npos) {
            if (*crashes_ > 0) {
                --*crashes_;
                std::lock_guard lock(mutex_);
                closed_ = true; // le worker tombe sans répondre
                return;
            }
            predict(id, req);
        } else if (req.find("\"type\":\"shutdown\"") != std::string::npos) {
            push(R"({"id":")" + id + R"(","type":"bye"})");
        }
    }
    void predict(const std::string& id, const std::string& req) {
        push(R"({"id":")" + id + R"(","type":"progress","stage":"starting_server"})");
        push(R"({"id":")" + id + R"(","type":"progress","stage":"generating_svg","fraction":0.5})");
        const std::filesystem::path job = field(req, "job_dir");
        auto input = image::load_image(job / "input.png");
        const auto p = req.find("\"points\":[[");
        if (!input || (p == std::string::npos && drawing_.empty())) {
            push(
                R"({"id":")" + id +
                R"(","type":"error","code":"INVALID_REQUEST","message":"invite invalide","details":""})");
            return;
        }
        const int w = input->width;
        const int h = input->height;
        int cx = w / 2;
        int cy = h / 2;
        if (p != std::string::npos) {
            cx = std::stoi(req.substr(p + 11));
            cy = std::stoi(req.substr(req.find(',', p + 11) + 1));
        }
        if (!drawing_.empty()) {
            std::ofstream(job / "view.svg") << "<svg/>";
        }
        std::filesystem::create_directories(job / "masks");
        std::string masks;
        const int radii[3] = {3, 8, 20};
        const char* confidences[3] = {"0.70", "0.95", "0.80"};
        for (int k = 0; k < 3; ++k) {
            image::Image mask;
            mask.width = w;
            mask.height = h;
            mask.rgba.assign(static_cast<std::size_t>(w * h * 4), 0);
            int area = 0;
            const int x0 = std::max(0, cx - radii[k]);
            const int y0 = std::max(0, cy - radii[k]);
            const int x1 = std::min(w, cx + radii[k] + 1);
            const int y1 = std::min(h, cy + radii[k] + 1);
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const bool in = x >= x0 && x < x1 && y >= y0 && y < y1;
                    const auto i = static_cast<std::size_t>((y * w + x) * 4);
                    const std::uint8_t v = in ? 255 : 0;
                    mask.rgba[i] = mask.rgba[i + 1] = mask.rgba[i + 2] = v;
                    mask.rgba[i + 3] = 255;
                    area += in ? 1 : 0;
                }
            }
            const auto png = image::encode_png(mask);
            const std::string file = "masks/m" + std::to_string(k) + ".png";
            std::ofstream(job / file, std::ios::binary)
                .write(reinterpret_cast<const char*>(png->data()),
                       static_cast<std::streamsize>(png->size()));
            masks += (k ? "," : "") + std::string(R"({"id":"m)") + std::to_string(k) +
                     R"(","file":")" + file + R"(","bbox_xywh":[)" + std::to_string(x0) + "," +
                     std::to_string(y0) + "," + std::to_string(x1 - x0) + "," +
                     std::to_string(y1 - y0) + R"(],"area_px":)" + std::to_string(area) +
                     R"(,"confidence":)" + confidences[k] + R"(,"prompt_index":0})";
        }
        push(R"({"id":")" + id +
             R"(","type":"result","image_sha256":"aa","transform":{"source_width":)" +
             std::to_string(w) + R"(,"source_height":)" + std::to_string(h) + R"(,"width":)" +
             std::to_string(w) + R"(,"height":)" + std::to_string(h) +
             R"(,"scale":1.0,"crop":null},"masks":[)" + masks +
             R"(],"elapsed_ms":1,"warnings":[])" + drawing_ + "}");
    }

    std::shared_ptr<int> crashes_;
    std::string drawing_;
    std::mutex mutex_;
    std::deque<std::string> out_;
    bool closed_{false};
};

inline ai_segmentation::TransportFactory fakePointBackend(std::shared_ptr<int> crashes = {}) {
    if (!crashes) {
        crashes = std::make_shared<int>(0);
    }
    return [crashes](const ai_segmentation::BackendConfig&)
               -> ai_segmentation::AiResult<std::unique_ptr<ai_segmentation::ITransport>> {
        return std::make_unique<FakePointTransport>(crashes);
    };
}

// Moteur qui redessine l'image en SVG et mesure `bad_fraction` (part mal redessinée).
inline ai_segmentation::TransportFactory fakeDrawingBackend(const std::string& bad_fraction) {
    return [bad_fraction](const ai_segmentation::BackendConfig&)
               -> ai_segmentation::AiResult<std::unique_ptr<ai_segmentation::ITransport>> {
        return std::make_unique<FakePointTransport>(
            std::make_shared<int>(0),
            R"(,"artifacts":{"svg":"view.svg"},"quality":{"mean_delta_e":9.0,"bad_fraction":)" +
                bad_fraction + "}");
    };
}

// Réglages IA qui déclarent ce faux backend (la commande n'est jamais lancée).
inline std::filesystem::path writeFakePointSettings(const std::filesystem::path& dir) {
    const auto path = dir / "os_fake_point_backends.json";
    std::ofstream(path)
        << R"({"schema":"openstitch.ai.backends/1","preferred":"fake","backends":[{"id":"fake","display_name":"Faux SAM","command":"python","args":[]}]})";
    return path;
}

} // namespace openstitch::test_support
