#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>
#include <QApplication>
#include <QMainWindow>
#include <QPointer>
#include <QThread>
#include <util/bmem.h>
#include "native-dock-widget.hpp"
#include "../framebridge/inspection-dock.hpp"
#include "../soma/inventory.hpp"
#include "../soma/interop/cue_recipe_v1.hpp"

namespace {
constexpr const char *dock_id = SOMA_MODULE_ID ".native-dock";
QPointer<SomaDockWidget> widget;
bool registered = false;
bool callback_registered = false;
bool cue_ready = false;
std::shared_ptr<soma::Synapse> runtime;

QString current_scene()
{
	obs_source_t *source = obs_frontend_get_current_scene();
	const QString result = source ? QString::fromUtf8(obs_source_get_name(source)) : QString();
	obs_source_release(source);
	return result;
}
QString current_inputs()
{
	const auto inputs = soma::discover();
	QString text;
	const auto append = [&text](const char *name, const soma::Inventory &inventory) {
		text += QString::fromUtf8(name) + QStringLiteral("\n");
		if (!inventory.valid)
			text += QStringLiteral("  No compatible inventory endpoint found.\n");
		else if (inventory.rows.empty())
			text += QStringLiteral("  No configured channels.\n");
		for (const auto &row : inventory.rows) {
			text += QStringLiteral("  %1 [%2; %3]\n")
					.arg(QString::fromStdString(row.label), QString::fromStdString(row.kind),
					     row.ambiguous ? QStringLiteral("ambiguous")
					     : row.enabled ? QStringLiteral("enabled")
							   : QStringLiteral("disabled"));
		}
	};
	append("Sight tracking", inputs.sight);
	append("Sound signals", inputs.sound);
	return text;
}
QString program_uuid()
{
	if (obs_frontend_preview_program_mode_active())
		return {}; // Do not infer program semantics from preview/studio controls.
	auto *scene = obs_frontend_get_current_scene();
	const auto uuid = scene ? QString::fromUtf8(obs_source_get_uuid(scene)) : QString{};
	obs_source_release(scene);
	return uuid;
}
soma::ActionSnapshot native_actions()
{
	QVector<soma::SceneTarget> scenes;
	const auto program = program_uuid();
	if (!program.isEmpty()) {
		obs_frontend_source_list list{};
		obs_frontend_get_scenes(&list);
		for (size_t i = 0; i < list.sources.num && scenes.size() < 64; ++i) {
			auto *source = list.sources.array[i];
			const auto uuid = QString::fromUtf8(obs_source_get_uuid(source));
			const auto name = QString::fromUtf8(obs_source_get_name(source));
			if (!obs_source_removed(source) && !uuid.isEmpty() && uuid.size() <= 64 && name.size() <= 256)
				scenes.append({uuid, name});
		}
		obs_frontend_source_list_free(&list);
	}
	auto result = soma::action_snapshot(soma::audio_targets(), scenes, program);
	char *collection = obs_frontend_get_current_scene_collection();
	result.collection = QString::fromUtf8(collection ? collection : "");
	bfree(collection);
	result.visual = soma_visual_authoring_snapshot();
	return result;
}
QJsonObject broadcast_snapshot()
{
	using Output = std::unique_ptr<obs_output_t, decltype(&obs_output_release)>;
	Output stream(obs_frontend_get_streaming_output(), obs_output_release);
	Output record(obs_frontend_get_recording_output(), obs_output_release);
	return {{"program_scene", current_scene()},
		{"streaming", obs_frontend_streaming_active()},
		{"recording", obs_frontend_recording_active()},
		{"replay_buffer", obs_frontend_replay_buffer_active()},
		{"virtual_camera", obs_frontend_virtualcam_active()},
		{"studio_mode", obs_frontend_preview_program_mode_active()},
		{"performance", soma::inspection_performance()},
		{"stream_output", soma::inspection_output(stream.get())},
		{"record_output", soma::inspection_output(record.get())}};
}

QJsonObject recording_health_snapshot()
{
	const bool active = obs_frontend_recording_active();
	char *destination = obs_frontend_get_current_record_output_path();
	char *last = active ? nullptr : obs_frontend_get_last_recording();
	const auto directory = QString::fromUtf8(destination ? destination : "");
	const auto lastFile = QString::fromUtf8(last ? last : "");
	bfree(destination);
	bfree(last);
	return soma::recording_health(directory, lastFile, active);
}

bool switch_program(const QString &uuid)
{
	if (obs_frontend_preview_program_mode_active())
		return false;
	auto *source = obs_get_source_by_uuid(uuid.toUtf8().constData());
	if (!source)
		return false;
	bool valid = !obs_source_removed(source) && obs_scene_from_source(source);
	if (valid)
		obs_frontend_set_current_scene(source);
	obs_source_release(source);
	return valid;
}
synapse::cue_v1::Result cue_recipe(const QString &operation, const QString &payload, const QString &)
{
	if ((operation != "validate" && operation != "apply") || !cue_ready || !runtime || !runtime->active() ||
	    obs_frontend_preview_program_mode_active())
		return {false, "Soma action provider unavailable or OBS Studio Mode active."};
	const auto obj = synapse::cue_v1::decode(payload);
	soma::WorkflowReview review;
	int satisfied = 0;
	if (!review.prepareSaved({{}, {}, obj.value("collection").toString(), obj.value("steps").toArray()},
				 native_actions(), satisfied))
		return {false, "Exact recipe targets unavailable, changed or wrong collection."};
	if (operation == "validate")
		return {true, "Exact targets validated; nothing executed."};
	int verified = 0;
	while (review.remaining() > 0) {
		if (!cue_ready || !runtime || !runtime->active() || obs_frontend_preview_program_mode_active())
			return {false, QString("Provider changed after %1 verified action(s).").arg(verified)};
		const auto result = review.apply(native_actions(), switch_program, program_uuid);
		if (result != "verified")
			return {false, QString("%1 after %2 verified action(s); no rollback.").arg(result).arg(verified)};
		++verified;
	}
	return {true, QString("%1 verified; %2 already satisfied.").arg(verified).arg(satisfied)};
}
void frontend_event(enum obs_frontend_event event, void *);

void unregister_dock()
{
	cue_ready = false;
	soma_visual_stop();
	if (runtime)
		runtime->shutdown();
	if (callback_registered) {
		callback_registered = false;
		obs_frontend_remove_event_callback(frontend_event, nullptr);
	}
	if (registered) {
		registered = false;
		obs_frontend_remove_dock(dock_id);
	}
	widget.clear();
	soma_visual_destroy();
	runtime.reset();
}

void frontend_event(enum obs_frontend_event event, void *)
{
	soma_visual_event(event);
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING || event == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED)
		cue_ready = true;
	else if (event == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING || event == OBS_FRONTEND_EVENT_EXIT)
		cue_ready = false;
	switch (event) {
	case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
		if (widget)
			widget->disarmAutomation();
		[[fallthrough]];
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		if (widget) {
			widget->refreshScene();
			widget->refreshPublicTargets();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
		if (widget) {
			widget->refreshScene();
			if (!obs_frontend_preview_program_mode_active())
				widget->notifySceneChanged();
		}
		break;
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
		if (widget)
			widget->disarmAutomation();
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
		if (widget)
			widget->invalidateActions();
		if (runtime) {
			runtime->stopPerception();
			runtime->cancelChat();
			runtime->peer().resetRequest();
			runtime->cancelRetrieval();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		if (widget) {
			widget->collectionChanged();
			widget->refreshScene();
		}
		break;
    case OBS_FRONTEND_EVENT_REPLAY_BUFFER_SAVED:
        if(widget){
            char *path=obs_frontend_get_last_replay();
            widget->replaySaved(QString::fromUtf8(path?path:""));
            bfree(path);
        }
        break;
    case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED:
    case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED:
        if(widget)widget->replayStateChanged();
        break;
	case OBS_FRONTEND_EVENT_RECORDING_STARTING:
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		if (widget)
			widget->recordingStarted();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		unregister_dock();
		break;
	default:
		break;
	}
}
} // namespace

extern "C" void soma_register_native_dock(void)
{
	// The module is also usable in headless libobs hosts. Do not invoke
	// frontend functions without a GUI, or construct Qt widgets off-thread.
	auto *app = qobject_cast<QApplication *>(QCoreApplication::instance());
	if (!app || QThread::currentThread() != app->thread())
		return;
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!main || runtime)
		return;
	char *profilePath = obs_module_config_path("model-profiles.json");
	const auto profileFile = QString::fromUtf8(profilePath ? profilePath : "");
	bfree(profilePath);
	char *agentPath = obs_module_config_path("agent-profiles.json");
	const auto agentFile = QString::fromUtf8(agentPath ? agentPath : "");
	bfree(agentPath);
	runtime = std::make_shared<soma::Synapse>(soma::read_selected, profileFile, agentFile);
	obs_frontend_add_event_callback(frontend_event, nullptr);
	callback_registered = true;

	auto *content = new SomaDockWidget(QString::fromUtf8(obs_module_text("NativeDock.CurrentScene")),
					   QString::fromUtf8(obs_module_text("NativeDock.NoScene")),
					   QString::fromUtf8(obs_module_text("NativeDock.Refresh")), current_scene,
					   current_inputs, soma::discover, {}, runtime, native_actions, switch_program,
					   program_uuid, broadcast_snapshot, soma_visual_create());
	runtime->setVisualReader(soma_visual_observation);
	soma_visual_set_changed([weak=std::weak_ptr<soma::Synapse>(runtime)]{
		if(auto owner=weak.lock())owner->visualSelectionChanged();
	});
	content->setCueDeckHost(main);
	content->setLogDirectory(soma::obs_log_directory(profileFile));
	content->setRecordingHealth(recording_health_snapshot);
	content->setRecordingProbeBackend([] {
		char *path = obs_frontend_get_last_recording();
		const auto result = QString::fromUtf8(path ? path : "");
		bfree(path);
		return result;
	}, obs_frontend_recording_active);
    if(auto *highlights=dynamic_cast<SomaHighlightsWidget*>(content->findChild<QWidget*>("soma-highlights"))){
        char *journal=obs_module_config_path("highlights-v1.json");
        highlights->setJournalFile(QString::fromUtf8(journal?journal:""));
        bfree(journal);
    }
    content->setReplayBackend([]{return obs_frontend_replay_buffer_active();},[]{
        if(obs_frontend_replay_buffer_active())obs_frontend_replay_buffer_save();
    });
	synapse::cue_v1::register_endpoint(content, synapse::cue_v1::action_endpoint, cue_recipe);
	// Register during module load, before OBS restores its saved dock state.
	// Do not call show(), setFloating(), or force a restored layout.
	if (!obs_frontend_add_dock_by_id(dock_id, obs_module_text("NativeDock.Name"), content)) {
		delete content;
		unregister_dock();
		obs_log(LOG_WARNING, "Native dock registration rejected");
		return;
	}
	widget = content;
	registered = true;
}

extern "C" void soma_register_visual_procedures(void){soma_visual_register_procedures();}

extern "C" void soma_unregister_native_dock(void)
{
	// Normal GUI shutdown already performed cleanup in EXIT.
	unregister_dock();
}

// Versioned, caller-owned obs_data objects. No callbacks across modules.
MODULE_EXPORT bool soma_inference_v1(obs_data_t *request, obs_data_t *response)
{
	auto *app = QCoreApplication::instance();
	if (!app || QThread::currentThread() != app->thread() || !request || !response || request == response ||
	    !runtime || !runtime->active())
		return false;
	obs_data_set_int(response, "version", 1);
	obs_data_set_bool(response, "enabled", runtime->peer().enabled());
	obs_data_set_string(response, "ticket", "");
	obs_data_set_string(response, "state", "rejected");
	obs_data_set_string(response, "text", "");
	obs_data_set_string(response, "error", "");
	if (obs_data_get_int(request, "version") != 1)
		return false;
	const auto op = soma::bounded_string(obs_data_get_string(request, "op"), 32);
	if (op == "discover") {
		obs_data_set_string(response, "state", runtime->peer().enabled() ? "ready" : "disabled");
		return true;
	}
	if (op == "submit") {
		const auto prompt = soma::bounded_string(obs_data_get_string(request, "prompt"), 32769);
		const auto ticket = runtime->submitPeer(QString::fromStdString(prompt));
		obs_data_set_string(response, "ticket", ticket.toUtf8().constData());
		obs_data_set_string(response, "state", ticket.isEmpty() ? "rejected" : "pending");
		return true;
	}
	const auto ticket = QString::fromStdString(soma::bounded_string(obs_data_get_string(request, "ticket"), 65));
	if (op == "read") {
		const auto result = runtime->peer().read(ticket);
		obs_data_set_string(response, "state", result.state.toUtf8().constData());
		obs_data_set_string(response, "text", result.text.toUtf8().constData());
		obs_data_set_string(response, "error", result.error.toUtf8().constData());
		return true;
	}
	if (op == "cancel" || op == "release") {
		const bool ok = op == "cancel" ? runtime->peer().cancel(ticket) : runtime->peer().release(ticket);
		obs_data_set_string(response, "state", ok ? (op == "cancel" ? "cancelled" : "released") : "rejected");
		return true;
	}
	return false;
}
