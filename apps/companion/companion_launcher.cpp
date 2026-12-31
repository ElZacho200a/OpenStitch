// SPDX-License-Identifier: Apache-2.0
#include "companion_launcher.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QProcess> // security-ok: lancement volontaire de la CLI de l'utilisateur (menu Aide)
#include <QStandardPaths>

#include <utility>

#include "openstitch/agent/agent.hpp"
#include "openstitch/mcp/live.hpp"

namespace openstitch::desktop {

QString ClaudeCodeLauncher::workspaceDir(const QString& dataDir) {
    return QDir(dataDir).filePath(
        QStringLiteral("companion/workspace-%1").arg(QCoreApplication::applicationPid()));
}

ClaudeCodeLauncher::Env ClaudeCodeLauncher::systemEnv() {
    Env env;
    env.findExecutable = [](const QString& name) {
        const QString found = QStandardPaths::findExecutable(name);
#ifdef _WIN32
        return found;
#else
        // Lancée depuis le Finder ou un menu, l'application n'a pas le PATH du terminal.
        const QDir home = QDir::home();
        return !found.isEmpty() ? found
                                : QStandardPaths::findExecutable(
                                      name, {home.filePath(QStringLiteral(".local/bin")),
                                             home.filePath(QStringLiteral(".claude/local")),
                                             QStringLiteral("/opt/homebrew/bin"),
                                             QStringLiteral("/usr/local/bin")});
#endif
    };
    env.startDetached = [](const QString& program, const QStringList& args,
                           const QString& workDir) {
        // security-ok: action explicite de l'utilisateur, programme = terminal ou claude trouves
        return QProcess::startDetached(program, args, workDir);
    };
    env.appDir = QCoreApplication::applicationDirPath();
    env.dataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return env;
}

namespace {

QString findMcpExe(const QString& appDir) {
    // Build de développement : `apps/desktop/<cfg>` (V1) ou `apps/desktop_v2/studio/<cfg>` (V2) ;
    // la configuration de l'application en cours passe avant l'autre.
    const QString cfg = QFileInfo(appDir).fileName();
    const bool releaseFirst = cfg == QStringLiteral("Release");
    const QString first = releaseFirst ? QStringLiteral("Release") : QStringLiteral("Debug");
    const QString second = releaseFirst ? QStringLiteral("Debug") : QStringLiteral("Release");
    QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("mcp/openstitch-mcp.exe")), // installeur
        QDir(appDir).filePath(QStringLiteral("openstitch-mcp.exe"))};
    for (const QString& depth : {QStringLiteral("../.."), QStringLiteral("../../..")}) {
        for (const QString& c : {first, second}) {
            candidates << QDir(appDir).filePath(depth + QStringLiteral("/mcp/") + c +
                                                QStringLiteral("/openstitch-mcp.exe"));
        }
    }
    candidates << QDir(appDir).filePath(QStringLiteral("mcp/openstitch-mcp")) // Linux
               << QDir(appDir).filePath(QStringLiteral("openstitch-mcp"));    // paquet macOS
    for (const QString& c : candidates) {
        if (QFileInfo::exists(c)) {
            return QDir::cleanPath(QFileInfo(c).absoluteFilePath());
        }
    }
    return {};
}

#ifdef __APPLE__
QString shellQuoted(QString text) {
    text.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + text + QLatin1Char('\'');
}
#endif

} // namespace

ClaudeCodeLauncher::Result ClaudeCodeLauncher::prepare(const Env& env, QString& executable,
                                                       QString& workspace) {
    QString claude = env.findExecutable(QStringLiteral("claude"));
    if (claude.isEmpty()) {
        claude = env.findExecutable(QStringLiteral("claude.cmd"));
    }
    if (claude.isEmpty()) {
        return Result::ClaudeNotFound;
    }
    const QString mcp = findMcpExe(env.appDir);
    if (mcp.isEmpty()) {
        return Result::McpNotFound;
    }
    const QString dir = workspaceDir(env.dataDir);
    QDir().mkpath(dir);
    if (!agent::write_claude_workspace(dir.toUtf8().toStdString(), mcp.toUtf8().toStdString(),
                                       static_cast<int>(QCoreApplication::applicationPid()))) {
        return Result::WorkspaceFailed;
    }
    // Skills de numérisation embarqués (openstitch-digitize + références) : auto-découverts par
    // Claude Code dans .claude/skills/.
    std::vector<agent::WorkspaceFile> skills;
    for (auto& [relative, content] : mcp::digitize_skill_files()) {
        skills.emplace_back(".claude/skills/openstitch-digitize/" + relative, std::move(content));
    }
    if (!agent::write_workspace_files(dir.toUtf8().toStdString(), skills)) {
        return Result::WorkspaceFailed;
    }
    executable = claude;
    workspace = dir;
    return Result::Started;
}

ClaudeCodeLauncher::Result ClaudeCodeLauncher::launch(const Env& env) {
    QString claude;
    QString dir;
    const Result ready = prepare(env, claude, dir);
    if (ready != Result::Started) {
        return ready;
    }
    const QString wt = env.findExecutable(QStringLiteral("wt"));
    bool started = false;
    if (!wt.isEmpty()) {
        started = env.startDetached(wt, {QStringLiteral("-d"), dir, claude}, dir);
    } else {
#ifdef _WIN32
        started = env.startDetached(QStringLiteral("cmd.exe"),
                                    {QStringLiteral("/c"), QStringLiteral("start"),
                                     QStringLiteral("Claude Code"), QStringLiteral("/D"), dir,
                                     QStringLiteral("cmd"), QStringLiteral("/k"), claude},
                                    dir);
#elif defined(__APPLE__)
        // Terminal n'accepte ni dossier ni commande en argument : il ouvre un script .command.
        const QString script = QDir(dir).filePath(QStringLiteral("claude.command"));
        QFile file(script);
        const QByteArray body = "#!/bin/sh\ncd " + shellQuoted(dir).toUtf8() + " && exec " +
                                shellQuoted(claude).toUtf8() + "\n";
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
            file.write(body) != body.size()) {
            return Result::LaunchFailed;
        }
        file.close();
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        started =
            env.startDetached(QStringLiteral("/usr/bin/open"),
                              {QStringLiteral("-a"), QStringLiteral("Terminal"), script}, dir);
#else
        // `x-terminal-emulator` n'existe que sur Debian et dérivés.
        QString terminal = QStringLiteral("x-terminal-emulator");
        QString option = QStringLiteral("-e");
        for (const auto& [name, flag] :
             {std::pair{"x-terminal-emulator", "-e"}, std::pair{"gnome-terminal", "--"},
              std::pair{"konsole", "-e"}, std::pair{"xfce4-terminal", "-x"},
              std::pair{"kitty", "--"}, std::pair{"alacritty", "-e"}, std::pair{"xterm", "-e"}}) {
            if (const QString found = env.findExecutable(QString::fromLatin1(name));
                !found.isEmpty()) {
                terminal = found;
                option = QString::fromLatin1(flag);
                break;
            }
        }
        started = env.startDetached(terminal, {option, claude}, dir);
#endif
    }
    return started ? Result::Started : Result::LaunchFailed;
}

QString ClaudeCodeLauncher::describe(Result result) {
    switch (result) {
    case Result::Started:
        return {};
    case Result::ClaudeNotFound:
        return QObject::tr("Claude Code n'est pas installé (commande « claude » introuvable). "
                           "Installez-le depuis claude.com/claude-code puis réessayez : "
                           "OpenStitch ne le fournit pas.");
    case Result::McpNotFound:
        return QObject::tr("openstitch-mcp est introuvable à côté de l'application.");
    case Result::WorkspaceFailed:
        return QObject::tr("Impossible de préparer l'espace de travail de Claude Code.");
    case Result::LaunchFailed:
        return QObject::tr("Le terminal n'a pas pu être lancé.");
    }
    return {};
}

} // namespace openstitch::desktop
