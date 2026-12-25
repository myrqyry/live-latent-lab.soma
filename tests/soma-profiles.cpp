#include "soma/model-profiles.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	QTemporaryDir dir;
	if (!dir.isValid())
		return 1;
	const auto file = dir.filePath("profiles.json");
	soma::ModelProfiles store(file);
	const auto root = dir.filePath("models");
	if (QFileInfo::exists(root) || store.browseDirectory() != root || !QFileInfo(root).isDir() ||
	    store.browseDirectory(true) != dir.filePath("runtimes") || !QFileInfo(dir.filePath("runtimes")).isDir() ||
	    !soma::ModelProfiles().browseDirectory().isEmpty())
		return 90;
	soma::ManagedModel::Config cfg{app.applicationFilePath(), dir.filePath("model.gguf"), 12, 2048, 4, true};
	if (!store.load() || !store.rows().isEmpty() || !store.save("Chat", cfg))
		return 2;
	soma::ModelProfiles reload(file);
	if (!reload.load() || reload.rows().size() != 1 || reload.rows().first().config.gpuLayers != 12 ||
	    reload.rows().first().config.modelPath != cfg.modelPath || !reload.rows().first().config.noThinking)
		return 3;
	// A dedicated last-token embedding profile must survive save/load, and
	// generation profiles must not carry non-default embedding-only settings.
	{
		const auto poolingFile = dir.filePath("pooling.json");
		QFile f(poolingFile);
		if (!f.open(QIODevice::WriteOnly))
			return 91;
		QJsonObject profile{{"name", "BitNet"},
				    {"executable", cfg.executable},
				    {"model", cfg.modelPath},
				    {"gpu_layers", 0},
				    {"context", 2048},
				    {"threads", 3},
				    {"no_thinking", false},
				    {"embedding", true},
				    {"embedding_pooling", "last"}};
		f.write(QJsonDocument(QJsonObject{{"version", 1}, {"profiles", QJsonArray{profile}}}).toJson());
		f.close();
		soma::ModelProfiles pooled(poolingFile);
		if (!pooled.load() || !pooled.save("BitNet", pooled.rows().first().config))
			return 92;
		if (!f.open(QIODevice::ReadOnly))
			return 93;
		const auto saved =
			QJsonDocument::fromJson(f.readAll()).object().value("profiles").toArray().first().toObject();
		f.close();
		if (saved.value("embedding_pooling").toString() != "last")
			return 94;
		auto selected = pooled.rows().first().config;
		selected.embeddingPooling = "invalid";
		if (pooled.save("Invalid", selected))
			return 95;
		selected.embeddingPooling = "last";
		selected.embedding = false;
		if (pooled.save("Generation", selected))
			return 96;
	}
	cfg.gpuLayers = 1000;
	if (reload.save("Bad", cfg))
		return 4;
	cfg.gpuLayers = 0;
	if (!reload.save("Chat", cfg) || reload.rows().size() != 1 || !reload.remove("Chat"))
		return 5;
	QFile gguf(dir.filePath("valid.gguf"));
	if (!gguf.open(QIODevice::WriteOnly) || gguf.write("GGUF", 4) != 4)
		return 6;
	gguf.close();
	QFile wrong(dir.filePath("wrong.gguf"));
	if (!wrong.open(QIODevice::WriteOnly) || wrong.write("nope", 4) != 4)
		return 7;
	wrong.close();
	auto models = soma::discover_models(dir.path());
	if (models.size() != 1 || models.first() != gguf.fileName())
		return 8;
	// Discovery separates auxiliary weights from primary candidates and only
	// suggests unambiguous, same-family filename matches. No model is loaded.
	for (const auto &name :
	     {"Qwen3-VL-4B-Q4_K_M.gguf", "mmproj-Qwen3-VL-4B-F16.gguf", "Qwen3-VL-4B-MTP-Q8_0.gguf",
	      "mmproj-Unrelated-F16.gguf", "Other-00002-of-00003.gguf", "Other-00001-of-00003.gguf"}) {
		QFile f(dir.filePath(name));
		if (!f.open(QIODevice::WriteOnly) || f.write("GGUFfixture") != 11)
			return 23;
	}
	const auto candidates = soma::discover_model_candidates(dir.path());
	const auto primary = std::find_if(candidates.begin(), candidates.end(),
					  [](const auto &c) { return c.name == "Qwen3-VL-4B-Q4_K_M.gguf"; });
	if (primary == candidates.end() || primary->kind != soma::ModelCandidateKind::Weights || primary->bytes != 11 ||
	    soma::suggest_model_auxiliary(*primary, candidates, soma::ModelCandidateKind::Projector) !=
		    dir.filePath("mmproj-Qwen3-VL-4B-F16.gguf") ||
	    soma::suggest_model_auxiliary(*primary, candidates, soma::ModelCandidateKind::Draft) !=
		    dir.filePath("Qwen3-VL-4B-MTP-Q8_0.gguf"))
		return 24;
	if (std::any_of(candidates.begin(), candidates.end(),
			[](const auto &c) { return c.name == "Other-00002-of-00003.gguf"; }))
		return 25;
	QFile another(dir.filePath("mmproj-Qwen3-VL-4B-Q8_0.gguf"));
	if (!another.open(QIODevice::WriteOnly) || another.write("GGUF") != 4)
		return 26;
	another.close();
	if (!soma::suggest_model_auxiliary(*primary, soma::discover_model_candidates(dir.path()),
					   soma::ModelCandidateKind::Projector)
		     .isEmpty())
		return 27;
	if (!soma::discover_model_candidates("relative").isEmpty())
		return 28;
	soma::ModelProfiles stale(file);
	if (!stale.load() || !reload.save("New", cfg) || stale.save("Stale", cfg))
		return 12;
	if (!stale.load() || !stale.save("Other", cfg) || reload.remove("New"))
		return 13;
	// Projectors are optional and backward-compatible, for either model role.
	if (!reload.load())
		return 14;
	cfg.embedding = true;
	cfg.projectorPath = dir.filePath("mmproj.gguf");
	if (!reload.save("Omni", cfg))
		return 15;
	soma::ModelProfiles omni(file);
	if (!omni.load() || omni.rows().last().config.projectorPath != cfg.projectorPath ||
	    !omni.rows().first().config.projectorPath.isEmpty())
		return 16;
	cfg.embedding = false;
	if (!omni.save("Vision generation", cfg))
		return 17;
	cfg.mtpDraftPath = dir.filePath("mtp.gguf");
	cfg.imageMaxTokens = 280;
	if (!omni.save("Gemma MTP", cfg))
		return 18;
	soma::ModelProfiles tuned(file);
	if (!tuned.load() || tuned.rows().last().config.mtpDraftPath != cfg.mtpDraftPath ||
	    tuned.rows().last().config.imageMaxTokens != 280 || tuned.rows().first().config.imageMaxTokens != 0)
		return 19;
	cfg.embedding = true;
	if (tuned.save("Embedding with drafter", cfg))
		return 20;
	cfg.embedding = false;
	cfg.imageMaxTokens = 2048;
	if (tuned.save("Invalid image budget", cfg))
		return 21;
	cfg.imageMaxTokens = 280;
	cfg.projectorPath.clear();
	if (tuned.save("Budget without projector", cfg))
		return 22;
	// Last-used references remain role-specific and survive a fresh reader.
	if (!tuned.remember("Vision generation", false) || !tuned.remember("Omni", true) ||
	    tuned.remember("Omni", false))
		return 29;
	soma::ModelProfiles recent(file);
	if (!recent.load() || recent.lastUsed(false) != "Vision generation" || recent.lastUsed(true) != "Omni")
		return 30;
	if (!recent.remove("Omni") || !recent.lastUsed(true).isEmpty() || recent.lastUsed(false) != "Vision generation")
		return 31;
	cfg.embedding = true;
	cfg.imageMaxTokens = 0;
	cfg.mtpDraftPath.clear();
	if (!recent.save("Vision generation", cfg) || !recent.lastUsed(false).isEmpty())
		return 32;
	if (tuned.remember("Gemma MTP", false))
		return 33;
	QFile corrupt(file);
	if (!corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate) || corrupt.write("bad", 3) != 3)
		return 9;
	corrupt.close();
	if (reload.load() || reload.save("Must not overwrite", cfg))
		return 10;
	if (!corrupt.open(QIODevice::ReadOnly) || corrupt.readAll() != "bad")
		return 11;
	{
		const auto budgetFile = dir.filePath("profiles-budget.json");
		soma::ModelProfiles budget(budgetFile);
		soma::ManagedModel::Config draft{
			app.applicationFilePath(), dir.filePath("draft-model.gguf"), 0, 1024, 2, true};
		if (draft.mtpDraftMax != 3 || !budget.load())
			return 34;
		draft.mtpDraftPath = dir.filePath("mtp.gguf");
		draft.mtpDraftMax = 5;
		if (!budget.save("Draft budget", draft))
			return 35;
		soma::ModelProfiles readBack(budgetFile);
		if (!readBack.load() || readBack.rows().size() != 1 || readBack.rows().first().config.mtpDraftMax != 5)
			return 36;
		draft.mtpDraftMax = 0;
		if (readBack.save("Invalid low", draft))
			return 37;
		draft.mtpDraftMax = 65;
		if (readBack.save("Invalid high", draft))
			return 38;
		draft.mtpDraftPath.clear();
		draft.mtpDraftMax = 16;
		draft.selfSpec = true;
		if (!readBack.save("Self spec", draft))
			return 44;
		soma::ModelProfiles selfRead(budgetFile);
		if (!selfRead.load())
			return 45;
		const bool selfSaved = std::any_of(selfRead.rows().begin(), selfRead.rows().end(), [](const auto &row) {
			return row.name == "Self spec" && !row.config.embedding && row.config.selfSpec &&
			       row.config.mtpDraftPath.isEmpty() && row.config.mtpDraftMax == 16;
		});
		if (!selfSaved)
			return 46;
		draft.mtpDraftPath = dir.filePath("mtp.gguf");
		if (selfRead.save("Conflict", draft))
			return 47;
		draft.mtpDraftPath.clear();
		draft.embedding = true;
		if (selfRead.save("Embedding self spec", draft))
			return 48;
		draft.embedding = false;
		draft.selfSpec = false;
		draft.mtpDraftPath = dir.filePath("mtp.gguf");
		draft.mtpDraftMax = 5;
		QFile source(budgetFile);
		if (!source.open(QIODevice::ReadOnly))
			return 39;
		auto doc = QJsonDocument::fromJson(source.readAll()).object();
		source.close();
		auto rows = doc.value("profiles").toArray();
		auto first = rows.first().toObject();
		first.remove("mtp_draft_max");
		first.remove("self_spec");
		doc["profiles"] = QJsonArray{first};
		QFile oldProfile(dir.filePath("old-profile.json"));
		if (!oldProfile.open(QIODevice::WriteOnly) || oldProfile.write(QJsonDocument(doc).toJson()) < 0 ||
		    !oldProfile.flush())
			return 40;
		oldProfile.close();
		soma::ModelProfiles legacy(dir.filePath("old-profile.json"));
		if (!legacy.load() || legacy.rows().size() != 1 || legacy.rows().first().config.mtpDraftMax != 3 ||
		    legacy.rows().first().config.selfSpec)
			return 41;
		first["mtp_draft_max"] = QStringLiteral("five");
		doc["profiles"] = QJsonArray{first};
		QFile badProfile(dir.filePath("bad-profile.json"));
		if (!badProfile.open(QIODevice::WriteOnly) || badProfile.write(QJsonDocument(doc).toJson()) < 0 ||
		    !badProfile.flush())
			return 42;
		badProfile.close();
		soma::ModelProfiles malformed(dir.filePath("bad-profile.json"));
		if (malformed.load())
			return 43;
		first["mtp_draft_max"] = 5;
		first["self_spec"] = QStringLiteral("yes");
		doc["profiles"] = QJsonArray{first};
		QFile badSelf(dir.filePath("bad-self-profile.json"));
		if (!badSelf.open(QIODevice::WriteOnly) || badSelf.write(QJsonDocument(doc).toJson()) < 0 ||
		    !badSelf.flush())
			return 49;
		badSelf.close();
		soma::ModelProfiles malformedSelf(dir.filePath("bad-self-profile.json"));
		if (malformedSelf.load())
			return 50;
	}
	puts("Profiles: atomic roundtrip, bounds, corrupt preservation, scoped discovery PASS");
}
