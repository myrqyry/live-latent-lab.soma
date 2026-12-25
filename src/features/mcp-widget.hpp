#pragma once
#include "output-panel.hpp"
#include "mcp-fields-widget.hpp"
#include "foreground-provider-widget.hpp"
#include <QToolButton>
#include "../soma/mcp-client.hpp"
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
class SomaMcpWidget final : public QWidget {
public:
	explicit SomaMcpWidget(std::shared_ptr<soma::Synapse> runtime, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime))
	{
		auto *l = new QVBoxLayout(this);
		auto *note = new QLabel(
			"Connect explicitly to a trusted local MCP server. Tools can have side effects. No credentials, automatic execution, or background model calls.",
			this);
		note->setWordWrap(true);
		l->addWidget(note);
		endpoint_ = new QLineEdit(this);
		endpoint_->setObjectName("soma-mcp-endpoint");
		endpoint_->setPlaceholderText("http://127.0.0.1:PORT/mcp");
		l->addWidget(endpoint_);
		recent_ = new QComboBox(this);
		recent_->setObjectName("soma-mcp-recent");
		recent_->setToolTip(
			"Recently connected loopback endpoints in this dock session; selecting one does not connect.");
		recent_->addItem("Recent endpoints (this session)");
		l->addWidget(recent_);
		connect(recent_, &QComboBox::activated, this, [this](int index) {
			if (index > 0 && endpoint_->isEnabled())
				endpoint_->setText(recent_->itemData(index).toString());
			recent_->setCurrentIndex(0);
		});
		connect_ = button(l, "Connect and discover", "soma-mcp-connect");
		disconnect_ = button(l, "Disconnect", "soma-mcp-disconnect");
		refresh_ = button(l, "Refresh tools", "soma-mcp-refresh");
		tools_ = new QComboBox(this);
		tools_->setObjectName("soma-mcp-tools");
		l->addWidget(tools_);
		schema_ = new QPlainTextEdit(this);
		schema_->setReadOnly(true);
		schema_->setMaximumHeight(150);
		schema_->setObjectName("soma-mcp-schema");
		description_ = new QLabel(this);
		description_->setTextFormat(Qt::PlainText);
		description_->setWordWrap(true);
		l->addWidget(description_);
		auto *schemaToggle = new QToolButton(this);
		schemaToggle->setText("Exact tool definition");
		schemaToggle->setCheckable(true);
		schemaToggle->setArrowType(Qt::RightArrow);
		schemaToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		l->addWidget(schemaToggle);
		l->addWidget(schema_);
		schema_->hide();
		connect(schemaToggle, &QToolButton::toggled, schema_, [this, schemaToggle](bool on) {
			schema_->setVisible(on);
			schemaToggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
		});
		question_ = new QLineEdit(this);
		question_->setPlaceholderText("Describe what you want the local tool to do");
		question_->setObjectName("soma-mcp-question");
		l->addWidget(question_);
		provider_ = new SomaForegroundProvider(runtime_, "soma-mcp", this);
		l->addWidget(provider_);

		selectDraft_ = button(l, "Find tool and draft arguments", "soma-mcp-select-draft");
		draft_ = button(l, "Draft arguments with local model", "soma-mcp-draft");
		args_ = new QPlainTextEdit(this);
		args_->setObjectName("soma-mcp-arguments");
		args_->setPlainText("{}");
		args_->setMaximumHeight(140);
		fields_ = new SomaMcpFields(args_, this);
		l->addWidget(fields_);
		fields_->onChanged = [this] {
			retireDraft();
			sync();
		};
		auto *advanced = new QToolButton(this);
		advanced->setObjectName("soma-mcp-advanced");
		advanced->setText("Advanced arguments JSON");
		advanced->setCheckable(true);
		advanced->setArrowType(Qt::RightArrow);
		advanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		l->addWidget(advanced);
		l->addWidget(args_);
		args_->hide();
		connect(advanced, &QToolButton::toggled, args_, [this, advanced](bool on) {
			args_->setVisible(on);
			advanced->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
		});
		call_ = button(l, "Review and call tool…", "soma-mcp-call");
		status_ = new QLabel(this);
		status_->setObjectName("soma-mcp-status");
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		l->addWidget(status_);
		result_ = new QPlainTextEdit(this);
		result_->setReadOnly(true);
		result_->setObjectName("soma-mcp-result");
		l->addWidget(soma_output_panel(result_, "Tool result", "soma-mcp-copy"), 1);
		rawResult_ = new QPlainTextEdit(this);
		rawResult_->setReadOnly(true);
		rawResult_->setObjectName("soma-mcp-raw-result");
		auto *rawPanel = soma_output_panel(rawResult_, "Raw result (bounded)", "soma-mcp-copy-raw");
		auto *rawToggle = new QToolButton(this);
		rawToggle->setText("Raw result JSON");
		rawToggle->setCheckable(true);
		rawToggle->setArrowType(Qt::RightArrow);
		rawToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		l->addWidget(rawToggle);
		l->addWidget(rawPanel);
		rawPanel->hide();
		connect(rawToggle, &QToolButton::toggled, rawPanel, [rawPanel, rawToggle](bool on) {
			rawPanel->setVisible(on);
			rawToggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
		});
		connect(connect_, &QPushButton::clicked, this, [this] {
			if (runtime_->active()) {
				retireDraft();
				clearModelDraft();
				if (client_.connectTo(endpoint_->text()))
					connectingEndpoint_ =
						soma::mcp_endpoint(endpoint_->text()).toString(QUrl::FullyEncoded);
				sync();
			}
		});
		connect(disconnect_, &QPushButton::clicked, this, [this] { reset(); });
		connect(refresh_, &QPushButton::clicked, this, [this] {
			retireDraft();
			clearModelDraft();
			client_.refresh();
			sync();
		});
		connect(tools_, &QComboBox::currentIndexChanged, this, [this] {
			retireDraft();
			clearModelDraft();
			args_->setPlainText("{}");
			showSchema();
			sync();
		});
		connect(args_, &QPlainTextEdit::textChanged, this, [this] {
			retireDraft();
			sync();
		});
		connect(question_, &QLineEdit::textChanged, this, [this] {
			retireDraft();
			clearModelDraft();
			sync();
		});
		connect(endpoint_, &QLineEdit::textChanged, this, [this] {
			++epoch_;
			clearModelDraft();
			sync();
		});
		connect(call_, &QPushButton::clicked, this, [this] { callTool(); });
		connect(draft_, &QPushButton::clicked, this, [this] { draftArgs(); });
		connect(selectDraft_, &QPushButton::clicked, this, [this] { selectAndDraft(); });
		connect(endpoint_, &QLineEdit::returnPressed, this, [this] {
			if (connect_->isEnabled())
				connect_->click();
		});
		connect(question_, &QLineEdit::returnPressed, this, [this] {
			if (draft_->isEnabled())
				draft_->click();
		});

		provider_->onChanged = [this] {
			retireDraft();
			clearModelDraft();
			sync();
		};
		QPointer<SomaMcpWidget> guard(this);
		const auto refreshState = [guard] {
			if (!guard)
				return;
			if (!guard->runtime_->active() && (guard->client_.ready() || guard->client_.busy()))
				guard->reset();
			else
				guard->sync();
		};
		clientListener_ = client_.listeners().add(refreshState);
		// MCP catalog notifications do not cover model request retirement.
		// A stale draft may intentionally skip its completion callback; the
		// runtime still has to reenable controls when that inference ends.
		runtimeListener_ = runtime_->listeners().add(refreshState);
		sync();
	}

	~SomaMcpWidget() override
	{
		runtime_->listeners().remove(runtimeListener_);
		client_.listeners().remove(clientListener_);
	}
	void setExternalTarget(SomaForegroundProvider::Target target)
	{
		provider_->setExternalTarget(std::move(target));
	}
	void reset()
	{
		retireDraft();
		clearModelDraft();
		client_.disconnect();
		args_->setPlainText("{}");
		question_->clear();
		sync();
	}

private:
	QPushButton *button(QVBoxLayout *l, const QString &label, const QString &id)
	{
		auto *b = new QPushButton(label, this);
		b->setObjectName(id);
		l->addWidget(b);
		return b;
	}
	QJsonObject selected() const { return tools_->currentData().toJsonObject(); }
	std::optional<QJsonObject> arguments() const
	{
		auto raw = args_->toPlainText().toUtf8();
		if (raw.size() > 8192)
			return {};
		QJsonParseError e;
		auto doc = QJsonDocument::fromJson(raw, &e);
		if (e.error != QJsonParseError::NoError || !doc.isObject())
			return {};
		return doc.object();
	}
	void retireDraft()
	{
		++epoch_;
		draftStatus_.clear();
	}
	void clearModelDraft()
	{
		lastModelDraft_.clear();
		lastDraftTool_.clear();
	}
	void rememberModelDraft()
	{
		lastModelDraft_ = args_->toPlainText();
		lastDraftTool_ = selected().value("name").toString();
	}
	QJsonObject revisionCarry() const
	{
		if (lastDraftTool_.isEmpty() || lastDraftTool_ != selected().value("name").toString())
			return {};
		auto carry = soma::mcp_revision_carry(lastModelDraft_, args_->toPlainText());
		if (!carry.isEmpty())
			carry["tool"] = lastDraftTool_;
		return carry;
	}
	void showSchema()
	{
		const auto tool = selected();
		schema_->setPlainText(QString::fromUtf8(QJsonDocument(tool).toJson(QJsonDocument::Indented)));
		description_->setText(tool.isEmpty() ? "Select a tool."
						     : tool.value("description").toString().left(2048));
		fields_->setSchema(tool.value("inputSchema").toObject());
	}
	void sync()
	{
		provider_->sync();
		const auto currentModel = provider_->stamp();
		if (currentModel != modelRevision_) {
			modelRevision_ = currentModel;
			retireDraft();
			clearModelDraft();
		}
		if (revision_ != client_.revision()) {
			revision_ = client_.revision();
			retireDraft();
			clearModelDraft();
			const auto before = selected();
			QSignalBlocker block(tools_);
			tools_->clear();
			int same = -1;
			for (const auto v : client_.tools()) {
				auto o = v.toObject();
				if (!before.isEmpty() && o.value("name") == before.value("name"))
					same = tools_->count();
				tools_->addItem(o.value("name").toString(), o);
			}
			// Preserve the named selection if its schema changes, but discard
			// arguments unless the entire definition is still identical.
			tools_->setCurrentIndex(same >= 0 ? same : before.isEmpty() && tools_->count() ? 0 : -1);
			if (selected() != before)
				args_->setPlainText("{}");
			showSchema();
		}
		if (client_.ready() && !connectingEndpoint_.isEmpty()) {
			const auto url = connectingEndpoint_;
			connectingEndpoint_.clear();
			const QSignalBlocker block(recent_);
			const int existing = recent_->findData(url);
			if (existing > 0)
				recent_->removeItem(existing);
			recent_->insertItem(1, url, url);
			while (recent_->count() > 9)
				recent_->removeItem(recent_->count() - 1);
			recent_->setCurrentIndex(0);
		} else if (!client_.busy() && !client_.ready()) {
			connectingEndpoint_.clear();
		}
		const bool idle = runtime_->active() && !client_.busy();
		endpoint_->setEnabled(idle && !client_.ready());
		recent_->setEnabled(endpoint_->isEnabled() && recent_->count() > 1);
		connect_->setEnabled(idle && !client_.ready() && !soma::mcp_endpoint(endpoint_->text()).isEmpty());
		disconnect_->setEnabled(client_.ready() || client_.busy());
		refresh_->setEnabled(idle && client_.ready());
		tools_->setEnabled(idle && client_.ready());
		args_->setEnabled(idle && client_.ready());
		fields_->setEnabled(idle && client_.ready());
		call_->setEnabled(idle && client_.ready() && !selected().isEmpty() && arguments().has_value() &&
				  fields_->validInput());
		draft_->setEnabled(idle && client_.ready() && !selected().isEmpty() && provider_->ready() &&
				   runtime_->canInteract() && !question_->text().trimmed().isEmpty());
		selectDraft_->setEnabled(idle && client_.ready() && !client_.tools().isEmpty() && provider_->ready() &&
					 runtime_->canInteract() && !question_->text().trimmed().isEmpty());
		selectDraft_->setToolTip(
			"Select one matching tool from the connected catalog and draft arguments locally; nothing is invoked.");
		connect_->setToolTip(!idle             ? "Wait for the current local request."
				     : client_.ready() ? "Disconnect the current endpoint first."
				     : soma::mcp_endpoint(endpoint_->text()).isEmpty()
					     ? "Enter a valid loopback MCP URL."
					     : "Connect to the local endpoint (Enter).");
		draft_->setToolTip(!idle                      ? "Wait for the current local request."
				   : !client_.ready()         ? "Connect to the local MCP endpoint."
				   : selected().isEmpty()     ? "Select a tool."
				   : !provider_->ready()      ? provider_->unavailable()
				   : !runtime_->canInteract() ? "Wait for the model."
				   : question_->text().trimmed().isEmpty()
					   ? "Describe the arguments."
					   : "Draft arguments (Enter); no tool is invoked.");
		call_->setToolTip(!idle || !client_.ready()  ? "Connect to an idle MCP endpoint."
				  : selected().isEmpty()     ? "Select a tool."
				  : !fields_->validInput()   ? "Finish the current field edit first."
				  : !arguments().has_value() ? "Arguments must be a valid JSON object."
							     : "Review the exact arguments before calling the tool.");
		lastClientStatus_ = client_.status();
		status_->setText(draftStatus_.isEmpty() ? lastClientStatus_ : draftStatus_);
		if (result_->toPlainText() != client_.readableResult())
			result_->setPlainText(client_.readableResult());
		if (rawResult_->toPlainText() != client_.result())
			rawResult_->setPlainText(client_.result());
	}
	void selectAndDraft()
	{
		if (!selectDraft_->isEnabled())
			return;
		const auto catalog = client_.tools();
		const auto prompt = soma::mcp_selection_prompt(question_->text(), catalog);
		if (prompt.isEmpty()) {
			draftStatus_ =
				"Catalog or request exceeds selection budget. Select a tool manually to draft its arguments.";
			sync();
			return;
		}
		const auto request = ++epoch_, revision = client_.revision();
		const auto model = provider_->stamp();
		QPointer<SomaMcpWidget> guard(this);
		const bool ok = provider_->submit(
			prompt,
			[guard, request, revision, model, catalog](QString text, QString error) {
				if (!guard || guard->epoch_ != request || guard->client_.revision() != revision ||
				    guard->provider_->stamp() != model)
					return;
				const auto result = error.isEmpty() ? soma::mcp_selection_result(text, catalog)
								    : std::nullopt;
				if (!result || result->tool.isEmpty()) {
					guard->draftStatus_ =
						!error.isEmpty() ? "Local tool selection failed: " + error
						: !result
							? "Invalid tool draft; selection and arguments unchanged."
							: "No matching tool or more information needed; selection and arguments unchanged.";
					guard->sync();
					return;
				}
				int index = -1;
				for (int i = 0; i < guard->tools_->count(); ++i)
					if (guard->tools_->itemData(i).toJsonObject() == result->tool)
						index = i;
				if (index < 0)
					return;
				// Selecting updates the exact definition and rebuilds the existing
				// scalar fields; the JSON remains the authoritative argument draft.
				guard->tools_->setCurrentIndex(index);
				guard->args_->setPlainText(QString::fromUtf8(
					QJsonDocument(result->arguments).toJson(QJsonDocument::Indented)));
				guard->rememberModelDraft();
				guard->draftStatus_ =
					"Tool selected and arguments drafted, not executed. Review schema and values.";
				guard->sync();
			},
			512, true);
		draftStatus_ = ok ? "Selecting a tool and drafting arguments locally…"
				  : "Local model unavailable or busy.";
		sync();
	}
	void draftArgs()
	{
		if (!draft_->isEnabled())
			return;
		auto tool = selected();
		auto question = question_->text();
		auto schema = QString::fromUtf8(QJsonDocument(tool).toJson(QJsonDocument::Compact));
		const auto prompt = soma::mcp_argument_prompt(schema, question, revisionCarry());
		if (prompt.isEmpty()) {
			draftStatus_ =
				"Tool schema, question or revision context exceeds drafting limit; enter arguments manually.";
			sync();
			return;
		}
		const auto request = ++epoch_, revision = client_.revision();
		const auto model = provider_->stamp();
		QPointer<SomaMcpWidget> guard(this);
		bool ok = provider_->submit(
			prompt,
			[guard, request, revision, model](QString text, QString error) {
				if (!guard || guard->epoch_ != request || guard->client_.revision() != revision ||
				    guard->provider_->stamp() != model)
					return;
				auto bytes = text.toUtf8();
				auto doc = QJsonDocument::fromJson(bytes);
				if (!error.isEmpty() || bytes.size() > 8192 || !doc.isObject()) {
					guard->draftStatus_ =
						error.isEmpty()
							? "Model did not return bounded JSON arguments; unchanged."
							: "Local JSON drafting failed: " + error;
					guard->sync();
					return;
				}
				guard->args_->setPlainText(QString::fromUtf8(doc.toJson(QJsonDocument::Indented)));
				guard->rememberModelDraft();
				guard->draftStatus_ = "Arguments drafted, not executed. Review schema and values.";
				guard->sync();
			},
			512, true);
		draftStatus_ = ok ? "Drafting arguments locally…" : "Local model unavailable or busy.";
		sync();
	}
	void callTool()
	{
		if (!call_->isEnabled())
			return;
		auto args = arguments();
		if (!args)
			return;
		auto tool = selected();
		auto revision = client_.revision(), request = epoch_;
		QMessageBox box(
			QMessageBox::Question, "Call external MCP tool",
			"Server: " + endpoint_->text() + "\nTool: " + tool.value("name").toString() + "\nArguments:\n" +
				QString::fromUtf8(QJsonDocument(*args).toJson(QJsonDocument::Indented)) +
				"\nThis server controls execution and may change state. Soma rechecks the tool definition, but does not validate all JSON Schema constraints or guarantee effects. Send this exact request?",
			QMessageBox::Yes | QMessageBox::Cancel, this);
		box.setTextFormat(Qt::PlainText);
		box.setDefaultButton(QMessageBox::Cancel);
		if (box.exec() != QMessageBox::Yes || request != epoch_ || revision != client_.revision() ||
		    !runtime_->active())
			return;
		retireDraft();
		clearModelDraft();
		client_.call(tool, *args);
		sync();
	}
	std::shared_ptr<soma::Synapse> runtime_;
	soma::McpClient client_;
	QLineEdit *endpoint_, *question_;
	QComboBox *tools_, *recent_;
	QPlainTextEdit *schema_, *args_, *result_, *rawResult_;
	SomaMcpFields *fields_;
	QPushButton *connect_, *disconnect_, *refresh_, *draft_, *selectDraft_, *call_;
	QLabel *status_, *description_;
	uint64_t epoch_ = 0, revision_ = 0;
	quint64 clientListener_ = 0, runtimeListener_ = 0;
	SomaForegroundProvider *provider_;
	SomaForegroundProvider::Stamp modelRevision_{};
	QString draftStatus_, lastClientStatus_, connectingEndpoint_;
	QString lastModelDraft_, lastDraftTool_;
};
