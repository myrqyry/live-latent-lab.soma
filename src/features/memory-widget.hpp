#pragma once
#include "output-panel.hpp"
#include "../soma/synapse.hpp"
#include <memory>
#include <QFormLayout>
#include <QFileDialog>
#include <QFile>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWidget>

inline QString somaEmbeddingMediaStartReason(bool active, bool busy, bool hasTarget, bool hasProjector, bool permits,
					     const QString &mime, bool checkMime = true)
{
	if (!active)
		return "Soma is shutting down.";
	if (!hasTarget)
		return "Start an embedding model in Models first.";
	if (!hasProjector)
		return "The selected embedding model has no multimodal projector.";
	if (busy)
		return "Wait for the current embedding request.";
	if (checkMime) {
		if (mime.isEmpty())
			return "Choose a readable PNG, JPEG or WAV file.";
		if (!permits)
			return "This embedding model does not declare support for that media type.";
	}
	return {};
}

class SomaMemoryWidget final : public QWidget {
public:
	struct Target {
		quint16 port;
		QString key, collection;
		uint64_t endpointRevision;
	};
	Target target() const
	{
		return {static_cast<quint16>(port_->value()), key_->text(), collection_->text(), endpointRevision_};
	}
	std::function<void()> onTargetChanged;
	explicit SomaMemoryWidget(std::shared_ptr<soma::Synapse> runtime, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime))
	{
		auto *layout = new QVBoxLayout(this);
		auto *intro = new QLabel(
			"Optional local Chimera vector server (default port 9931). For built-in semantic memory without Chimera, use Local memory.",
			this);
		intro->setObjectName("soma-memory-intro");
		intro->setWordWrap(true);
		layout->addWidget(intro);
		auto *form = new QFormLayout;
		layout->addLayout(form);
		auto *port = port_ = new QSpinBox(this);
		port->setObjectName("soma-memory-port");
		port->setRange(1, 65535);
		port->setValue(9931);
		form->addRow(QStringLiteral("Local port"), port);
		auto *key = key_ = new QLineEdit(this);
		key->setObjectName("soma-memory-key");
		key->setEchoMode(QLineEdit::Password);
		form->addRow(QStringLiteral("API key"), key);
		auto *collection = collection_ = new QLineEdit(this);
		collection->setObjectName("soma-memory-collection");
		collection->setPlaceholderText(QStringLiteral("Collection name"));
		form->addRow(QStringLiteral("Collection"), collection);
		connect(port, &QSpinBox::valueChanged, this, [this] {
			++endpointRevision_;
			if (onTargetChanged)
				onTargetChanged();
		});
		connect(key, &QLineEdit::textChanged, this, [this] {
			++endpointRevision_;
			if (onTargetChanged)
				onTargetChanged();
		});
		connect(collection, &QLineEdit::textChanged, this, [this] {
			if (onTargetChanged)
				onTargetChanged();
		});
		auto *source = new QLineEdit(this);
		source->setPlaceholderText(QStringLiteral("Document provenance"));
		form->addRow(QStringLiteral("Source"), source);
		auto *input = new QPlainTextEdit(this);
		input->setObjectName("soma-memory-input");
		input->setPlaceholderText(QStringLiteral("Text to store or search query"));
		layout->addWidget(input, 1);
		auto *formStatus = new QLabel(this);
		formStatus->setObjectName("soma-memory-form-status");
		formStatus->setWordWrap(true);
		layout->addWidget(formStatus);
		auto *actions = new QHBoxLayout;
		layout->addLayout(actions);
		auto *create = new QPushButton(QStringLiteral("Create"), this);
		auto *ingest = new QPushButton(QStringLiteral("Store"), this);
		auto *search = new QPushButton(QStringLiteral("Search"), this);
		search->setObjectName(QStringLiteral("soma-memory-search"));
		auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
		for (auto *button : {create, ingest, search, cancel})
			actions->addWidget(button);
		auto *output = new QPlainTextEdit(this);
		output->setObjectName(QStringLiteral("soma-memory-result"));
		output->setReadOnly(true);
		output->setPlaceholderText(QStringLiteral("Memory operation results"));
		layout->addWidget(soma_output_panel(output, "Memory result", "soma-memory-copy"), 1);
		auto *embed = new QPushButton("Test managed embedding", this);
		embed->setObjectName("soma-embedding-test");
		auto *embeddingResult = new QPlainTextEdit(this);
		embeddingResult->setObjectName("soma-embedding-result");
		embeddingResult->setReadOnly(true);
		embeddingResult->setPlaceholderText("Standalone vector test; not inserted into Chimera");
		layout->addWidget(embed);
		auto *cancelEmbed = new QPushButton("Cancel embedding", this);
		layout->addWidget(cancelEmbed);
		connect(cancelEmbed, &QPushButton::clicked, this, [=] {
			runtime_->cancelEmbedding();
			embeddingResult->setPlainText("Embedding cancelled locally.");
		});
		layout->addWidget(embeddingResult);
		connect(embed, &QPushButton::clicked, this, [=] {
			if (!runtime_->embedManaged(input->toPlainText(), [embeddingResult](QJsonObject result,
											    QString error) {
				    if (!error.isEmpty()) {
					    embeddingResult->setPlainText(error);
					    return;
				    }
				    const auto vector = result.value("data")
								.toArray()
								.first()
								.toObject()
								.value("embedding")
								.toArray();
				    QJsonArray sample;
				    for (qsizetype i = 0; i < std::min<qsizetype>(8, vector.size()); ++i)
					    sample.append(vector.at(i));
				    embeddingResult->setPlainText(
					    QStringLiteral("%1 dimensions; first values: %2")
						    .arg(vector.size())
						    .arg(QString::fromUtf8(
							    QJsonDocument(sample).toJson(QJsonDocument::Compact))));
			    }))
				embeddingResult->setPlainText(
					"Start an embedding model in Models and enter text; only one request at a time.");
			else
				embeddingResult->setPlainText("Embedding locally…");
		});
		auto *media = new QPushButton("Test local image/audio embedding", this);
		media->setObjectName("soma-embedding-media-test");
		layout->addWidget(media);
		connect(media, &QPushButton::clicked, this, [=] {
			const auto &embedding = runtime_->embeddingModel();
			const auto target = embedding.target();
			const QString early = somaEmbeddingMediaStartReason(
				runtime_->active(), runtime_->embeddingBusy(), target.has_value(),
				target && target->projectorConfigured, false, QString(), false);
			if (!early.isEmpty()) {
				embeddingResult->setPlainText(early);
				return;
			}
			const auto path = QFileDialog::getOpenFileName(this, "Select a small local image or WAV", {},
								       "Media (*.png *.jpg *.jpeg *.wav)");
			if (path.isEmpty())
				return;
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly) || file.size() > 180000) {
				embeddingResult->setPlainText(
					"Select a readable PNG, JPEG or WAV no larger than 180000 bytes.");
				return;
			}
			const auto bytes = file.read(180001);
			QString mime = bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")) ? "image/png"
				       : bytes.startsWith(QByteArray::fromHex("ffd8ff"))         ? "image/jpeg"
				       : bytes.startsWith("RIFF")                                ? "audio/wav"
												 : QString{};
			const QString reason =
				somaEmbeddingMediaStartReason(runtime_->active(), runtime_->embeddingBusy(),
							      target.has_value(), target && target->projectorConfigured,
							      !mime.isEmpty() && target->media.permits(mime), mime);
			if (!reason.isEmpty()) {
				embeddingResult->setPlainText(reason);
				return;
			}
			if (runtime_->embedManagedMedia(mime, bytes, [embeddingResult](QJsonObject r, QString e) {
				    auto v = r.value("data").toArray();
				    embeddingResult->setPlainText(
					    e.isEmpty() && !v.isEmpty()
						    ? QStringLiteral(
							      "%1 dimensions; local media embedding returned. Not indexed.")
							      .arg(v.first()
									   .toObject()
									   .value("embedding")
									   .toArray()
									   .size())
						    : e);
			    })) {
				embeddingResult->setPlainText("Embedding selected media locally…");
			} else {
				embeddingResult->setPlainText(
					"Embedding could not start; check the embedding model and server.");
			}
		});
		auto busy = [=](bool active) {
			const bool keyValid = soma::MemoryClient::valid_key(key->text());
			const bool collectionValid = soma::MemoryClient::valid_collection(collection->text());
			const bool ready = runtime_->active() && !active && keyValid && collectionValid;
			const auto text = input->toPlainText();
			create->setEnabled(ready);
			ingest->setEnabled(ready && soma::MemoryClient::valid_text(text, 32768) &&
					   soma::MemoryClient::valid_text(source->text(), 1024));
			search->setEnabled(ready && soma::MemoryClient::valid_text(text, 8192));
			cancel->setEnabled(active);
			const QString reason =
				!keyValid ? "Enter a valid Chimera API key."
				: !collectionValid
					? "Enter a collection name (1–64 letters, digits, underscores or hyphens)."
				: !soma::MemoryClient::valid_text(text, 8192)
					? "Enter a query of up to 8192 UTF-8 bytes to search."
					: QString();
			formStatus->setText(reason);
			formStatus->setVisible(!reason.isEmpty());
			search->setToolTip(reason);
			create->setToolTip(!keyValid || !collectionValid ? reason : QString());
			ingest->setToolTip(!keyValid || !collectionValid
						   ? reason
						   : "Enter text (up to 32768 UTF-8 bytes) and document provenance.");
		};
		for (auto *field : {key, collection, source})
			connect(field, &QLineEdit::textChanged, this, [=] { busy(runtime_->memoryBusy()); });
		connect(input, &QPlainTextEdit::textChanged, this, [=] { busy(runtime_->memoryBusy()); });
		busy(false);
		auto complete = [output, busy](QJsonObject result, QString error) {
			busy(false);
			if (!error.isEmpty()) {
				output->setPlainText(error);
				return;
			}
			if (result.value("data").isArray()) {
				QString text;
				for (const auto hit : result.value("data").toArray()) {
					auto row = hit.toObject();
					text += row.value("source_uri").toString() + QStringLiteral("\n") +
						row.value("text").toString() + QStringLiteral("\n\n");
				}
				output->setPlainText(text.isEmpty() ? QStringLiteral("No matching documents") : text);
			} else {
				output->setPlainText(
					QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Indented)));
			}
		};
		auto started = [output, busy](bool accepted) {
			busy(accepted);
			output->setPlainText(accepted ? QStringLiteral("Working locally…")
						      : QStringLiteral("Check collection, API key and input."));
		};
		connect(create, &QPushButton::clicked, this, [=] {
			started(runtime_->create(static_cast<quint16>(port->value()), key->text(), collection->text(),
						 complete));
		});
		connect(ingest, &QPushButton::clicked, this, [=] {
			started(runtime_->ingest(static_cast<quint16>(port->value()), key->text(), collection->text(),
						 input->toPlainText(), source->text(), complete));
		});
		connect(search, &QPushButton::clicked, this, [=] {
			started(runtime_->search(static_cast<quint16>(port->value()), key->text(), collection->text(),
						 input->toPlainText(), complete));
		});
		connect(cancel, &QPushButton::clicked, this, [=] {
			runtime_->cancelMemory();
			busy(false);
			output->setPlainText(
				QStringLiteral("Request cancelled locally; a submitted write may still complete."));
		});
	}

	~SomaMemoryWidget() override
	{
		runtime_->cancelMemory();
		runtime_->cancelEmbedding();
	}

private:
	uint64_t endpointRevision_ = 0;
	QSpinBox *port_;
	QLineEdit *key_, *collection_;
	std::shared_ptr<soma::Synapse> runtime_;
};
