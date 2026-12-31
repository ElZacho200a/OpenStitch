// SPDX-License-Identifier: Apache-2.0
#include "claude_backend.hpp"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QThreadPool>
#include <QTimer>
#include <set>

#include <nlohmann/json.hpp>

// clang-format off
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h> // après windows.h : l'ordre alphabétique casse la compilation
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#else
#include <QLibrary>
#endif
// clang-format on

namespace openstitch::desktop {

// --- Réglages ---------------------------------------------------------------------------------

namespace companion_settings {

bool providerEnabled() {
    return QSettings().value(QStringLiteral("ai/companion/enabled"), false).toBool();
}
void setProviderEnabled(bool on) {
    QSettings().setValue(QStringLiteral("ai/companion/enabled"), on);
}
bool fullyDisabled() {
    return QSettings().value(QStringLiteral("ai/companion/off"), false).toBool();
}
void setFullyDisabled(bool off) {
    QSettings().setValue(QStringLiteral("ai/companion/off"), off);
}
QString model() {
    return QSettings()
        .value(QStringLiteral("ai/companion/model"), QStringLiteral("claude-sonnet-5-5"))
        .toString();
}
void setModel(const QString& model) {
    QSettings().setValue(QStringLiteral("ai/companion/model"), model);
}
bool autoApply() {
    return QSettings().value(QStringLiteral("ai/companion/autoApply"), true).toBool();
}
void setAutoApply(bool on) {
    QSettings().setValue(QStringLiteral("ai/companion/autoApply"), on);
}
bool autoSemanticAnalysis() {
    return QSettings().value(QStringLiteral("ai/companion/autoSemantic"), false).toBool();
}
void setAutoSemanticAnalysis(bool on) {
    QSettings().setValue(QStringLiteral("ai/companion/autoSemantic"), on);
}
bool diagnosticsEnabled() {
    return QSettings().value(QStringLiteral("ai/companion/diagnostics"), false).toBool();
}
void setDiagnosticsEnabled(bool on) {
    QSettings().setValue(QStringLiteral("ai/companion/diagnostics"), on);
}
bool diagnosticsContentConsent() {
    return QSettings().value(QStringLiteral("ai/companion/diagnosticsContent"), false).toBool();
}
void setDiagnosticsContentConsent(bool on) {
    QSettings().setValue(QStringLiteral("ai/companion/diagnosticsContent"), on);
}

} // namespace companion_settings

// --- HTTP -------------------------------------------------------------------------------------

agent::HttpResponse QtHttpClient::post(const std::string& url,
                                       const std::vector<agent::HttpHeader>& headers,
                                       const std::string& body, std::chrono::milliseconds timeout,
                                       const agent::CancelToken& cancel) {
    agent::HttpResponse out;
    QNetworkAccessManager manager; // créé dans le fil appelant : jamais partagé entre fils
    QNetworkRequest request{QUrl(QString::fromStdString(url))};
    for (const auto& h : headers) {
        request.setRawHeader(QByteArray::fromStdString(h.name), QByteArray::fromStdString(h.value));
    }
    request.setTransferTimeout(static_cast<int>(timeout.count()));
    QNetworkReply* reply = manager.post(request, QByteArray::fromStdString(body));
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    bool cancelled = false;
    QTimer poll;
    poll.setInterval(50);
    QObject::connect(&poll, &QTimer::timeout, &poll, [&] {
        if (cancel.cancelled() && !cancelled) {
            cancelled = true;
            reply->abort();
        }
    });
    poll.start();
    loop.exec();
    poll.stop();
    out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    out.body = reply->readAll().toStdString();
    out.cancelled = cancelled;
    out.timed_out = !cancelled && reply->error() == QNetworkReply::OperationCanceledError;
    if (out.status == 0 && !out.timed_out && !cancelled) {
        out.error = reply->errorString().toStdString(); // le texte ne contient jamais la clé
    }
    const QByteArray retry = reply->rawHeader("retry-after");
    if (!retry.isEmpty()) {
        out.retry_after_ms = retry.toInt() * 1000;
    }
    reply->deleteLater();
    return out;
}

// --- Stockage sécurisé ------------------------------------------------------------------------

namespace {

#ifdef _WIN32
class WindowsCredentialStore final : public agent::ISecretStore {
public:
    [[nodiscard]] bool available() const override { return true; }

    [[nodiscard]] std::optional<std::string> read(const std::string& key) override {
        PCREDENTIALW cred = nullptr;
        const std::wstring target = widen(key);
        if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &cred) || cred == nullptr) {
            return std::nullopt;
        }
        std::string secret(reinterpret_cast<const char*>(cred->CredentialBlob),
                           cred->CredentialBlobSize);
        CredFree(cred);
        return secret;
    }

    bool write(const std::string& key, const std::string& secret) override {
        std::wstring target = widen(key);
        CREDENTIALW cred{};
        cred.Type = CRED_TYPE_GENERIC;
        cred.TargetName = target.data();
        cred.CredentialBlobSize = static_cast<DWORD>(secret.size());
        cred.CredentialBlob =
            reinterpret_cast<LPBYTE>(const_cast<char*>(secret.data())); // lu seulement par l'API
        cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
        return CredWriteW(&cred, 0) != FALSE;
    }

    bool remove(const std::string& key) override {
        const std::wstring target = widen(key);
        return CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) != FALSE;
    }

private:
    static std::wstring widen(const std::string& s) {
        return QString::fromStdString(s).toStdWString();
    }
};
#elif defined(__APPLE__)
// Trousseau de session de macOS.
class KeychainSecretStore final : public agent::ISecretStore {
public:
    [[nodiscard]] bool available() const override { return true; }

    [[nodiscard]] std::optional<std::string> read(const std::string& key) override {
        const Ref query = makeQuery(key);
        CFDictionarySetValue(query.dict(), kSecReturnData, kCFBooleanTrue);
        CFTypeRef result = nullptr;
        if (SecItemCopyMatching(query.dict(), &result) != errSecSuccess || result == nullptr) {
            return std::nullopt;
        }
        const Ref owner{result};
        const auto data = static_cast<CFDataRef>(result);
        return std::string(reinterpret_cast<const char*>(CFDataGetBytePtr(data)),
                           static_cast<std::size_t>(CFDataGetLength(data)));
    }

    bool write(const std::string& key, const std::string& secret) override {
        remove(key);
        const Ref item = makeQuery(key);
        const Ref data{CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(secret.data()),
                                    static_cast<CFIndex>(secret.size()))};
        CFDictionarySetValue(item.dict(), kSecValueData, data.value);
        return SecItemAdd(item.dict(), nullptr) == errSecSuccess;
    }

    bool remove(const std::string& key) override {
        return SecItemDelete(makeQuery(key).dict()) == errSecSuccess;
    }

private:
    struct Ref {
        explicit Ref(CFTypeRef v) : value(v) {}
        ~Ref() {
            if (value != nullptr) {
                CFRelease(value);
            }
        }
        Ref(const Ref&) = delete;
        Ref& operator=(const Ref&) = delete;
        [[nodiscard]] CFMutableDictionaryRef dict() const {
            return static_cast<CFMutableDictionaryRef>(const_cast<void*>(value));
        }
        CFTypeRef value;
    };

    static Ref makeQuery(const std::string& key) {
        const auto dict = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                    &kCFTypeDictionaryValueCallBacks);
        const Ref service{CFStringCreateWithCString(nullptr, key.c_str(), kCFStringEncodingUTF8)};
        CFDictionarySetValue(dict, kSecClass, kSecClassGenericPassword);
        CFDictionarySetValue(dict, kSecAttrService, service.value);
        CFDictionarySetValue(dict, kSecAttrAccount, CFSTR("OpenStitch"));
        return Ref{dict};
    }
};
using SystemSecretStore = KeychainSecretStore;
#else
// Trousseau du bureau Linux (GNOME, KDE…) par libsecret, chargée à l'exécution : une session sans
// trousseau garde l'application utilisable, sans enregistrement de clé.
class LibsecretStore final : public agent::ISecretStore {
public:
    LibsecretStore() : library_(QStringLiteral("secret-1"), 0) {
        lookup_ = reinterpret_cast<Lookup>(library_.resolve("secret_password_lookup_sync"));
        store_ = reinterpret_cast<Store>(library_.resolve("secret_password_store_sync"));
        clear_ = reinterpret_cast<Clear>(library_.resolve("secret_password_clear_sync"));
        free_ = reinterpret_cast<Free>(library_.resolve("secret_password_free"));
    }

    [[nodiscard]] bool available() const override {
        return lookup_ != nullptr && store_ != nullptr && clear_ != nullptr && free_ != nullptr;
    }

    [[nodiscard]] std::optional<std::string> read(const std::string& key) override {
        if (!available()) {
            return std::nullopt;
        }
        char* found = lookup_(&kSchema, nullptr, nullptr, "key", key.c_str(), nullptr);
        if (found == nullptr) {
            return std::nullopt;
        }
        std::string secret(found);
        free_(found);
        return secret;
    }

    bool write(const std::string& key, const std::string& secret) override {
        return available() && store_(&kSchema, nullptr, "OpenStitch Studio", secret.c_str(),
                                     nullptr, nullptr, "key", key.c_str(), nullptr) != 0;
    }

    bool remove(const std::string& key) override {
        return available() && clear_(&kSchema, nullptr, nullptr, "key", key.c_str(), nullptr) != 0;
    }

private:
    // Disposition publique et stable de SecretSchema (libsecret/secret-schema.h).
    struct Attribute {
        const char* name;
        int type; // 0 = chaîne
    };
    struct Schema {
        const char* name;
        int flags;
        Attribute attributes[32];
        int reserved;
        void* reservedPointers[7];
    };
    using Lookup = char* (*)(const Schema*, void*, void**, ...);
    using Store = int (*)(const Schema*, const char*, const char*, const char*, void*, void**, ...);
    using Clear = int (*)(const Schema*, void*, void**, ...);
    using Free = void (*)(char*);

    static constexpr Schema kSchema{"io.github.elzacho200a.openstitch", 0, {{"key", 0}}, 0, {}};

    QLibrary library_;
    Lookup lookup_{nullptr};
    Store store_{nullptr};
    Clear clear_{nullptr};
    Free free_{nullptr};
};
using SystemSecretStore = LibsecretStore;
#endif

} // namespace

std::unique_ptr<agent::ISecretStore> makeSystemSecretStore() {
#ifdef _WIN32
    return std::make_unique<WindowsCredentialStore>();
#else
    return std::make_unique<SystemSecretStore>();
#endif
}

// --- Outils du projet -------------------------------------------------------------------------

std::vector<agent::ToolSpec> LiveToolHost::tools() {
    // Le chat à clé API reste en lecture + modification annulable : jamais de fichier ni de
    // numérisation complète (réservés au Claude Code intégré, qui passe par le pont MCP).
    auto specs = nlohmann::json::parse(mcp::live_tools_json());
    nlohmann::json kept = nlohmann::json::array();
    for (const auto& spec : specs) {
        const std::string name = spec.value("name", std::string{});
        const auto policy = mcp::live_policy(name);
        if (policy == mcp::LivePolicy::HostFile || policy == mcp::LivePolicy::Replace ||
            name == "live_permission") {
            continue;
        }
        kept.push_back(spec);
    }
    return agent::parse_tool_specs(kept.dump());
}

agent::ToolHostResult LiveToolHost::call(const std::string& name, const std::string& args_json) {
    if (gui_.isNull()) {
        agent::ToolHostResult gone;
        gone.is_error = true;
        agent::ContentBlock b;
        b.text = "l'application se ferme";
        gone.content.push_back(std::move(b));
        return gone;
    }
    std::shared_ptr<mcp::LivePendingCall> pending;
    QMetaObject::invokeMethod(
        gui_.data(), [&] { pending = service_.begin(name, args_json); },
        Qt::BlockingQueuedConnection);
    pending->run(); // calcul sur la copie figée, hors fil GUI
    std::string reply;
    QMetaObject::invokeMethod(
        gui_.data(), [&] { reply = service_.finish(*pending); }, Qt::BlockingQueuedConnection);
    return agent::parse_tool_result(reply);
}

// --- Backend Claude ---------------------------------------------------------------------------

namespace {

constexpr const char* kSystemPrompt =
    "Tu es le compagnon IA d'OpenStitch Studio, un logiciel de numérisation de broderie machine. "
    "Tu travailles sur le projet actuellement ouvert, uniquement avec les outils fournis.\n"
    "- Commence par live_context (ou live_status) : révision, sélection, palette des FILS, "
    "objets.\n"
    "- Ciblage : live_target (« orange », « #RRGGBB », « selection »). Si ambiguous=true, pose la "
    "question avec live_ask_user (l'utilisateur choisit dans le panneau) AVANT toute "
    "modification.\n"
    "- Satin : live_plan_satin compare skeleton / parallel_sweep / medial_axis et justifie les "
    "refus ; live_preview montre l'avant/après (points, sauts, constats, risque textile, rendu) "
    "sur une copie.\n"
    "- Predicted est une compensation de tirage EMPIRIQUE, non calibrée sur machine : dis-le.\n"
    "- Au plus 3 itérations d'amélioration par demande ; chaque application est un point de "
    "reprise (Ctrl+Z).\n"
    "- Les outils de lecture (project_inspect, project_palette, project_select, project_check, "
    "project_render, project_satin_compare, project_fabric_risk…) ne modifient jamais le projet.\n"
    "- Pour modifier : prépare d'abord project_apply avec dry_run=true, résume le résultat, puis "
    "appelle project_apply sans dry_run. L'utilisateur approuve chaque modification, qui s'annule "
    "en une étape.\n"
    "- Nettoyage répétitif, à toutes les phases (via project_apply, une seule étape d'annulation) "
    ": "
    "image_denoise puis segment_image ; seg_reduce_colors / seg_merge_colors (fusion de teintes "
    "proches), seg_clean_islands (îlots parasites), seg_merge_regions, seg_remove_region, "
    "seg_recolor_region ; smooth_shapes, simplify_shapes, remove_small_pieces, fill_small_holes "
    "(formes). Les opérations seg_* agissent sur la segmentation, pas sur les objets déjà "
    "numérisés : dis-le si les formes doivent être revectorisées.\n"
    "- Ne promets jamais de convertir toute forme en satin : justifie les refus et garde le "
    "tatami quand c'est nécessaire. Ne confonds pas teinte de segmentation et couleur de fil.\n"
    "- Tu ne peux ni ouvrir, ni enregistrer, ni exporter de fichier, ni exécuter de commande.\n"
    "Réponds en français, de façon concise.";

class RunObserver final : public agent::IAgentObserver {
public:
    RunObserver(ClaudeCompanionBackend* backend, agent::DiagnosticLog* log,
                std::shared_ptr<std::atomic<bool>> alive,
                const std::atomic<std::uint64_t>* generation, std::uint64_t epoch)
        : backend_(backend), log_(log), alive_(std::move(alive)), generation_(generation),
          epoch_(epoch) {}

    bool current() const { return alive_->load() && generation_->load() == epoch_; }
    void on_text(const std::string& text) override {
        if (current()) {
            emit backend_->assistantText(QString::fromStdString(text));
        }
    }
    void on_tool_call(const std::string& name, const std::string& args_json,
                      const agent::ToolHostResult& result, const std::string& refusal) override {
        if (!current()) {
            return;
        }
        CompanionToolCall card;
        card.tool = QString::fromStdString(name);
        card.summary = QString::fromStdString(agent::describe_arguments(args_json));
        card.isError = result.is_error || !refusal.empty();
        if (card.isError) {
            const std::string detail = agent::first_text(result);
            card.refusal = QString::fromStdString(refusal.empty() ? detail : refusal);
            if (card.refusal.size() > 400) {
                card.refusal = card.refusal.left(400) + QStringLiteral("…");
            }
        }
        if (log_ != nullptr) {
            log_->record("tool", name + (card.isError ? " erreur" : " ok"));
            log_->record_content("tool_args", name + " " + args_json);
        }
        emit backend_->toolCalled(card);
    }
    void on_usage(const agent::Usage&, const agent::Usage& total) override {
        if (current()) {
            emit backend_->usage(total.input_tokens, total.output_tokens);
        }
    }

private:
    ClaudeCompanionBackend* backend_;
    agent::DiagnosticLog* log_;
    std::shared_ptr<std::atomic<bool>> alive_;
    const std::atomic<std::uint64_t>* generation_;
    std::uint64_t epoch_;
};

QString hintFor(const QString& code) {
    if (code == QLatin1String(agent::code::kAuth)) {
        return QObject::tr(" Vérifiez la clé dans les réglages du compagnon IA.");
    }
    if (code == QLatin1String(agent::code::kQuota)) {
        return QObject::tr(" Réessayez plus tard ou vérifiez votre quota chez le fournisseur.");
    }
    if (code == QLatin1String(agent::code::kNetwork) ||
        code == QLatin1String(agent::code::kTimeout)) {
        return QObject::tr(" OpenStitch reste utilisable hors ligne.");
    }
    return {};
}

} // namespace

ClaudeCompanionBackend::ClaudeCompanionBackend(mcp::LiveService& service,
                                               agent::ISecretStore& secrets,
                                               ProviderFactory factory, QObject* parent)
    : CompanionBackend(parent), service_(service), secrets_(secrets), factory_(std::move(factory)),
      alive_(std::make_shared<std::atomic<bool>>(true)) {
    qRegisterMetaType<CompanionToolCall>(); // signaux émis depuis le fil de travail (file
                                            // d'attente)
    if (!factory_) {
        factory_ = [](const std::string& key, const std::string& model) {
            // Le client HTTP vit autant que le fournisseur (propriété partagée).
            struct Holder final : agent::IAgentProvider {
                QtHttpClient http;
                std::unique_ptr<agent::AnthropicProvider> provider;
                [[nodiscard]] std::string name() const override { return provider->name(); }
                [[nodiscard]] agent::ProviderCapabilities capabilities() const override {
                    return provider->capabilities();
                }
                agent::ProviderResult complete(const agent::ProviderRequest& r,
                                               const agent::CancelToken& c) override {
                    return provider->complete(r, c);
                }
            };
            auto holder = std::make_shared<Holder>();
            agent::AnthropicOptions options;
            options.model = model;
            holder->provider =
                std::make_unique<agent::AnthropicProvider>(holder->http, key, options);
            return std::static_pointer_cast<agent::IAgentProvider>(holder);
        };
    }
    refresh();
}

ClaudeCompanionBackend::~ClaudeCompanionBackend() {
    alive_->store(false);
    if (token_) {
        token_->cancel();
    }
    QThreadPool::globalInstance()->waitForDone(5000);
}

QString ClaudeCompanionBackend::providerName() const {
    return tr(
        "Anthropic (Claude) — les messages et résultats d'outils sont envoyés à api.anthropic.com");
}

bool ClaudeCompanionBackend::available() const {
    return available_;
}

void ClaudeCompanionBackend::refresh() {
    available_ = !companion_settings::fullyDisabled() && companion_settings::providerEnabled() &&
                 secrets_.available() && secrets_.read(companion_settings::kSecretKey).has_value();
}

void ClaudeCompanionBackend::resetConversation() {
    // Historique uniquement utilisé sur le fil GUI. Le worker modifie sa propre copie :
    // une réponse tardive ne peut pas repeupler l'historique d'un autre document.
    ++generation_;
    cancel();
    history_.clear();
}

void ClaudeCompanionBackend::decide(bool) {
    // Les approbations passent par le dock (barrière d'approbation du pont) ; rien à faire ici.
}

void ClaudeCompanionBackend::cancel() {
    if (token_) {
        token_->cancel();
    }
}

void ClaudeCompanionBackend::send(const QString& userText) {
    if (running_.exchange(true)) {
        return;
    }
    refresh();
    const auto key = available_ ? secrets_.read(companion_settings::kSecretKey) : std::nullopt;
    if (!key) {
        running_ = false;
        emit failed(tr("Aucune clé API disponible : configurez-la dans Aide ▸ Compagnon IA…"));
        emit finished();
        return;
    }
    token_ = std::make_shared<agent::CancelToken>();
    const std::string text = userText.toStdString();
    const std::string apiKey = *key;
    const std::string model = companion_settings::model().toStdString();
    const auto generation = generation_.load();
    auto history = history_;
    auto alive = alive_;
    auto token = token_;
    QPointer<ClaudeCompanionBackend> self(this);
    agent::DiagnosticLog* log = log_;
    if (log != nullptr) {
        log->add_secret(apiKey);
        log->record("request", "chars=" + std::to_string(text.size()) + " modele=" + model);
        log->record_content("user_message", text);
    }
    QThreadPool::globalInstance()->start([=, this, history = std::move(history)]() mutable {
        RunObserver observer(this, log, alive, &generation_, generation);
        LiveToolHost host(service_, this);
        std::shared_ptr<agent::IAgentProvider> provider = factory_(apiKey, model);
        agent::RunnerOptions options;
        options.model = model;
        options.system = kSystemPrompt;
        std::set<std::string> allowed;
        for (const auto& spec : host.tools()) {
            allowed.insert(spec.name);
        }
        agent::ToolPolicy policy(allowed, {"bash", "shell", "project_open", "project_save",
                                           "project_export", "project_new", "project_digitize"});
        agent::AgentRunner runner(*provider, host, policy, options);
        const agent::RunOutcome outcome = runner.run(history, text, observer, *token);
        if (log != nullptr) {
            log->record(
                "finished",
                "statut=" + std::to_string(static_cast<int>(outcome.status)) +
                    " etapes=" + std::to_string(outcome.steps) +
                    " jetons_in=" + std::to_string(outcome.usage.input_tokens) +
                    " jetons_out=" + std::to_string(outcome.usage.output_tokens) +
                    (outcome.error.code.empty() ? std::string{} : " code=" + outcome.error.code));
        }
        // Même si le document a changé, il faut émettre finished() pour libérer le dock.
        // La lambda GUI écartera uniquement l’historique et les erreurs périmés.
        if (!alive->load()) {
            return;
        }
        QString message;
        switch (outcome.status) {
        case agent::RunOutcome::Status::Failed:
        case agent::RunOutcome::Status::StepLimit:
            message = QString::fromStdString(agent::redact(outcome.error.message, {apiKey})) +
                      hintFor(QString::fromStdString(outcome.error.code));
            break;
        case agent::RunOutcome::Status::BudgetExceeded:
            message = tr("Budget de jetons atteint : la demande est arrêtée.");
            break;
        default:
            break;
        }
        if (self.isNull()) {
            return;
        }
        QMetaObject::invokeMethod(
            self.data(),
            [self, message, generation, history = std::move(history)]() mutable {
                if (self == nullptr) {
                    return;
                }
                self->running_ = false;
                if (self->generation_.load() == generation) {
                    self->history_ = std::move(history);
                    if (!message.isEmpty()) {
                        emit self->failed(message);
                    }
                }
                emit self->finished();
            },
            Qt::QueuedConnection);
    });
}

} // namespace openstitch::desktop
