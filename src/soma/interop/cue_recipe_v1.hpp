#pragma once
#include <QAction>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QThread>
#include <QVariantMap>
#include <functional>

namespace synapse::cue_v1 {
// Optional, GUI-thread-only, same-process protocol. No linked plugin symbols
// or retained provider pointers. This is not a sandbox/security boundary.
// Only explicit UI save or authorized manual cue execution may request a write.
inline constexpr auto import_endpoint = "aftermarket-synapse-cue-import-v1";
inline constexpr auto action_endpoint = "soma-synapse-cue-action-v1";
inline constexpr auto request_property = "synapseCueRequestV1";
inline constexpr auto response_property = "synapseCueResponseV1";
inline constexpr auto busy_property = "synapseCueBusyV1";
inline constexpr int max_payload = 12288;

inline QJsonObject decode(const QString &payload)
{
    const auto bytes = payload.toUtf8();
    if (bytes.isEmpty() || bytes.size() > max_payload || payload.contains(QChar(0)))
        return {};
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(bytes, &error);
    const auto obj = doc.object();
    const auto collection = obj.value("collection").toString();
    const auto steps = obj.value("steps").toArray();
    if (error.error != QJsonParseError::NoError || !doc.isObject() || obj.size() != 3 ||
        obj.value("version") != 1 || collection.trimmed().isEmpty() ||
        collection.toUtf8().size() > 1024 || collection.contains(QChar(0)) ||
        steps.isEmpty() || steps.size() > 4 ||
        QJsonDocument(steps).toJson(QJsonDocument::Compact).size() > 8192)
        return {};
    for (const auto &row : steps)
        if (!row.isObject())
            return {};
    return obj;
}
inline QString encode(const QString &collection, const QJsonArray &steps)
{
    const auto text = QString::fromUtf8(QJsonDocument(QJsonObject{
        {"version", 1}, {"collection", collection}, {"steps", steps}
    }).toJson(QJsonDocument::Compact));
    return decode(text).isEmpty() ? QString{} : text;
}
inline bool gui_thread()
{
    return QCoreApplication::instance() &&
        QThread::currentThread() == QCoreApplication::instance()->thread();
}
inline QAction *endpoint(QObject *host, const char *name)
{
    if (!host || !name || !*name || !gui_thread())
        return nullptr;
    const auto found = host->findChildren<QAction *>(QString::fromLatin1(name));
    return found.size() == 1 && found.first()->isEnabled() &&
        !found.first()->property(busy_property).toBool() ? found.first() : nullptr;
}
struct Result { bool ok = false; QString message; };
using Handler = std::function<Result(const QString &, const QString &, const QString &)>;
inline QAction *register_endpoint(QObject *owner, const char *name, Handler handler)
{
    auto *action = new QAction(owner);
    action->setObjectName(QString::fromLatin1(name));
    // Not inserted into a menu or registered as an OBS hotkey.
    QObject::connect(action, &QAction::triggered, action, [action, handler = std::move(handler)] {
        if (!gui_thread() || !action->property(busy_property).toBool() ||
            action->property(response_property).isValid())
            return;
        const auto req = action->property(request_property).toMap();
        if (req.size() != 3)
            return;
        const auto operation = req.value("operation").toString();
        const auto payload = req.value("payload").toString();
        const auto name = req.value("name").toString();
        if (decode(payload).isEmpty() || name.toUtf8().size() > 128 || name.contains(QChar(0)))
            return;
        // Consume before dispatch; recursive trigger cannot repeat the operation.
        action->setProperty(request_property, QVariant{});
        QPointer<QAction> guard(action);
        const auto result = handler(operation, payload, name);
        if (guard)
            guard->setProperty(response_property, QVariantMap{{"ok", result.ok}, {"message", result.message.left(1024)}});
    }, Qt::DirectConnection);
    return action;
}
inline Result call(QObject *host, const char *route, const QString &operation,
                   const QString &payload, const QString &name = {})
{
    if (decode(payload).isEmpty())
        return {false, "Invalid bounded recipe."};
    QPointer<QAction> action(endpoint(host, route));
    if (!action)
        return {false, "Companion action provider unavailable or busy."};
    action->setProperty(busy_property, true);
    action->setProperty(response_property, QVariant{});
    action->setProperty(request_property, QVariantMap{
        {"operation", operation}, {"payload", payload}, {"name", name}});
    action->trigger();
    if (!action)
        return {false, "Companion provider closed."};
    const auto reply = action->property(response_property).toMap();
    action->setProperty(request_property, QVariant{});
    action->setProperty(response_property, QVariant{});
    action->setProperty(busy_property, false);
    if (reply.size() != 2 || !reply.contains("ok") || !reply.contains("message"))
        return {false, "Companion provider did not return a result."};
    return {reply.value("ok").toBool(), reply.value("message").toString()};
}
}
