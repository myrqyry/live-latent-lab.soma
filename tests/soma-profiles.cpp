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
	if (QFileInfo::exists(root) || store.browseDirectory() != root ||
	    !QFileInfo(root).isDir() ||
	    store.browseDirectory(true) != dir.filePath("runtimes") ||
	    !QFileInfo(dir.filePath("runtimes")).isDir() ||
	    !soma::ModelProfiles().browseDirectory().isEmpty())
		return 90;
	soma::ManagedModel::Config cfg{app.applicationFilePath(), dir.filePath("model.gguf"), 12, 2048, 4, true};
	if (!store.load() || !store.rows().isEmpty() || !store.save("Chat", cfg))
		return 2;
	soma::ModelProfiles reload(file);
	if (!reload.load() || reload.rows().size() != 1 || reload.rows().first().config.gpuLayers != 12 ||
	    reload.rows().first().config.modelPath != cfg.modelPath || !reload.rows().first().config.noThinking)
		return 3;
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
	puts("Profiles: atomic roundtrip, bounds, corrupt preservation, scoped discovery PASS");
}
