// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/properties_panel.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "editor/built_in_interfaces.h"
#include "editor/parameter_table.h"
#include "editor/property_values.h"
#include "editor/system_checks.h"
#include "editor/system_edits.h"
#include "gui/design_tokens.h"
#include "gui/parameter_table_view.h"
#include "gui/sidebar_form.h"
#include "gui/validated_line_edit.h"
#include "osi/trace_file_name.h"

namespace vecosim::gui {

namespace {

QString SystemSubject() { return QStringLiteral("system"); }

QString Text(const std::string& text) { return QString::fromStdString(text); }

QString FmiVersionText(const fmi::FmiVersion version) { return version == fmi::FmiVersion::kFmi3 ? QStringLiteral("3.0") : QStringLiteral("2.0"); }

std::optional<std::string> OptionalText(const QString& text) {
    std::string trimmed = editor::Trimmed(text.toStdString());
    return trimmed.empty() ? std::nullopt : std::optional<std::string>(std::move(trimmed));
}

QString ParameterValue(const ssp::SsdComponent& component, std::string_view name) {
    const auto found = std::find_if(component.parameters.begin(), component.parameters.end(), [name](const ssp::SsdParameter& parameter) { return parameter.name == name; });
    return found == component.parameters.end() ? QString() : Text(found->value);
}

// The text of a field widget of the form: a label, a line edit or a choice; for a composite field, its label (the note
// beside a line edit, e.g. the rate beside the step size).
QString FieldText(const QWidget* widget) {
    if (const auto* label = qobject_cast<const QLabel*>(widget)) {
        return label->text();
    }
    if (const auto* line = qobject_cast<const QLineEdit*>(widget)) {
        return line->text();
    }
    if (const auto* combo = qobject_cast<const QComboBox*>(widget)) {
        return combo->currentText();
    }
    if (widget != nullptr) {
        if (const auto* label = widget->findChild<QLabel*>(QString(), Qt::FindDirectChildrenOnly)) {
            return label->text();
        }
        if (const auto* line = widget->findChild<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly)) {
            return line->text();
        }
    }
    return {};
}

// The form of the panel, laid out like the left menu's sections (sidebar_form, design_tokens): right-aligned labels in
// a column of one width, so that the fields line up in the system view, the node views and the connection view.
void SetUpForm(QFormLayout& form) {
    form.setContentsMargins(0, 0, 0, 0);
    form.setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form.setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form.setRowWrapPolicy(QFormLayout::DontWrapRows);
    form.setHorizontalSpacing(design_tokens::kFormColumnSpacing);
    form.setVerticalSpacing(design_tokens::kFormRowSpacing);
}

}  // namespace

PropertiesPanel::PropertiesPanel(QWidget* parent)
    : QWidget(parent),
      title_(new QLabel(this)),
      content_(new QWidget(this)),
      form_(new QFormLayout(content_)),
      note_(new QLabel(this)),
      inputs_(new QTreeWidget(this)),
      parameters_(new ParameterTableView(this)),
      filler_(new QWidget(this)) {
    QFont title_font = title_->font();
    title_font.setBold(true);
    title_->setFont(title_font);
    title_->setObjectName(QStringLiteral("properties_title"));
    title_->setWordWrap(true);
    SetUpForm(*form_);
    note_->setWordWrap(true);
    note_->setObjectName(QStringLiteral("properties_note"));
    inputs_->setObjectName(QStringLiteral("visualizer_inputs"));
    inputs_->setColumnCount(3);
    inputs_->setHeaderLabels({tr("Input"), tr("Producer"), tr("Message type")});
    inputs_->setRootIsDecorated(false);
    inputs_->setUniformRowHeights(true);
    inputs_->setAlternatingRowColors(true);
    inputs_->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    inputs_->header()->setStretchLastSection(true);
    parameters_->SetCommitter([this](const DocumentEdit& edit, const QString& label) { Commit(edit, label); });

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(title_);
    layout->addWidget(content_);
    layout->addWidget(note_);
    layout->addWidget(inputs_, 1);
    layout->addWidget(parameters_, 1);
    layout->addWidget(filler_, 1);
    Clear();
}

void PropertiesPanel::SetEditHandler(EditHandler handler) { edit_handler_ = std::move(handler); }

void PropertiesPanel::SetPathAsker(PathAsker asker) {
    path_asker_ = asker;
    parameters_->SetPathAsker(std::move(asker));
}

void PropertiesPanel::SetEditable(const bool editable) {
    editable_ = editable;
    parameters_->SetEditable(editable);
}

void PropertiesPanel::SetBaseDirectory(const std::filesystem::path& directory) { base_directory_ = directory; }

void PropertiesPanel::Clear() {
    Reset(tr("No system"), QString());
    note_->setText(tr("Open a system (.ssd) to see its components here."));
    note_->show();
}

void PropertiesPanel::Reset(const QString& title, const QString& subject) {
    // Remember the field being edited, so that filling the panel again for the same subject keeps it.
    focused_.reset();
    auto* focus = qobject_cast<ValidatedLineEdit*>(QApplication::focusWidget());
    if (focus != nullptr && content_->isAncestorOf(focus)) {
        focused_ = FocusedField {subject_, focus->objectName(), focus->text(), focus->isModified(), focus->cursorPosition()};
    }
    subject_ = subject;
    title_->setText(title);

    // The old rows go when control is back in the event loop: a field may be in the middle of its own signal. Their
    // signals are blocked, so losing the focus commits nothing.
    QWidget* old = content_;
    for (QWidget* child : old->findChildren<QWidget*>()) {
        child->blockSignals(true);
    }
    content_ = new QWidget(this);  // NOLINT(cppcoreguidelines-owning-memory): owned by this panel
    form_ = new QFormLayout(content_);
    SetUpForm(*form_);
    delete layout()->replaceWidget(old, content_);  // the layout item of the old rows is ours to delete
    old->hide();
    old->setParent(nullptr);  // no longer found among the panel's children
    retired_.emplace_back(old);
    QMetaObject::invokeMethod(this, [this] { retired_.clear(); }, Qt::QueuedConnection);

    note_->clear();
    note_->hide();
    inputs_->clear();
    inputs_->hide();
    parameters_->hide();
    filler_->show();
}

void PropertiesPanel::RestoreFocus() {
    if (!focused_ || focused_->subject != subject_) {
        return;
    }
    ValidatedLineEdit* field = Field(focused_->name);
    if (field == nullptr) {
        return;
    }
    field->setFocus(Qt::OtherFocusReason);
    if (focused_->modified && field->text() != focused_->text) {
        field->setText(focused_->text);
        field->setModified(true);
    }
    field->setCursorPosition(std::min(focused_->cursor, static_cast<int>(field->text().size())));
}

void PropertiesPanel::Commit(const DocumentEdit& edit, const QString& label, const QString& field) {
    if (!editable_ || !edit_handler_) {
        return;
    }
    // After the signal that caused the edit has returned: applying it fills this panel again.
    QMetaObject::invokeMethod(
        this,
        [this, edit, label, field] {
            const QString problem = edit_handler_ ? edit_handler_(edit, label) : QString();
            if (problem.isEmpty()) {
                return;
            }
            // A refused edit leaves the panel as it was: the text field of the same name shows why; other controls
            // (choices, check boxes) are filled again from the document.
            if (ValidatedLineEdit* target = field.isEmpty() ? nullptr : Field(field)) {
                target->MarkInvalid(problem);
            } else {
                emit EditRefused();
            }
        },
        Qt::QueuedConnection);
}

QString PropertiesPanel::Title() const { return title_->text(); }

QString PropertiesPanel::Property(const QString& label) const {
    for (int row = 0; row < form_->rowCount(); ++row) {
        const auto* label_item = form_->itemAt(row, QFormLayout::LabelRole);
        const auto* field_item = form_->itemAt(row, QFormLayout::FieldRole);
        const auto* label_widget = label_item != nullptr ? qobject_cast<QLabel*>(label_item->widget()) : nullptr;
        if (label_widget != nullptr && field_item != nullptr && label_widget->text() == label) {
            return FieldText(field_item->widget());
        }
    }
    return {};
}

ValidatedLineEdit* PropertiesPanel::Field(const QString& name) const { return content_->findChild<ValidatedLineEdit*>(name); }

QTreeWidget* PropertiesPanel::Table() const { return inputs_->isHidden() ? parameters_->Table() : inputs_; }

void PropertiesPanel::AddProperty(const QString& label, const QString& value, const QString& tool_tip) {
    auto* field = new QLabel(value, content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    field->setWordWrap(true);
    field->setTextInteractionFlags(Qt::TextSelectableByMouse);
    field->setToolTip(tool_tip);
    AddRow(label, field);
}

void PropertiesPanel::AddRow(const QString& label, QWidget* field) {
    // The label column of the left menu's forms (sidebar_form): one width in every view, labels right-aligned.
    form_->addRow(sidebar_form::Label(label, content_), field);
}

ValidatedLineEdit* PropertiesPanel::AddField(const QString& label, const QString& name, const QString& text) {
    auto* field = new ValidatedLineEdit(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    field->setObjectName(name);
    field->SetCommittedText(text);
    field->setReadOnly(!editable_);
    AddRow(label, field);
    return field;
}

void PropertiesPanel::AddProblems(const std::vector<editor::SystemProblem>& problems) {
    if (!problems.empty()) {
        AddProperty(tr("Problems"), Text(editor::ProblemsText(problems)));
    }
}

void PropertiesPanel::ShowSystem(const ssp::SsdDocument& document, const QString& path, const std::vector<editor::SystemProblem>& problems) {
    Reset(Text(document.name), SystemSubject());
    ValidatedLineEdit* name = AddField(tr("Name"), QStringLiteral("system_name"), Text(document.name));
    name->SetChecker([](const QString& text) { return text.trimmed().isEmpty() ? tr("A system needs a name.") : QString(); });
    name->SetCommitter([this](const QString& text) {
        const std::string value = editor::Trimmed(text.toStdString());
        Commit([value](const ssp::SsdDocument& system) { return editor::SetSystemName(system, value); }, tr("Rename System"), QStringLiteral("system_name"));
    });
    AddProperty(tr("File"), path.isEmpty() ? tr("Not saved yet") : QFileInfo(path).fileName(), path);
    AddProperty(tr("Components"), QString::number(document.components.size()));
    AddSystemSettings(document);
    // The summary of all problems is in the status bar; here only those of the system itself, as nodes and
    // connections list theirs.
    std::vector<editor::SystemProblem> own;
    std::copy_if(problems.begin(), problems.end(), std::back_inserter(own),
                 [](const editor::SystemProblem& problem) { return problem.components.empty() && !problem.connection.has_value(); });
    AddProblems(own);
    note_->setText(tr("Select a node or a connection to see its properties."));
    note_->show();
    RestoreFocus();
}

void PropertiesPanel::AddSystemSettings(const ssp::SsdDocument& document) {
    // These are values of the SSD itself, not overrides of one run.
    const auto commit_experiment = [this](std::function<void(ssp::SsdExperiment&)> change, const QString& label, const QString& field) {
        Commit(
            [change = std::move(change)](const ssp::SsdDocument& system) {
                ssp::SsdExperiment experiment = system.experiment;
                change(experiment);
                return editor::SetExperiment(system, experiment);
            },
            label, field);
    };
    const auto time_check = [](const QString& text) {
        const auto problem = editor::TimeProblem(text.toStdString());
        return problem ? Text(*problem) : QString();
    };

    ValidatedLineEdit* start = AddField(tr("Start time (s)"), QStringLiteral("start_time"), Text(document.experiment.start_time.value_or(std::string())));
    start->setPlaceholderText(QStringLiteral("0"));
    start->SetHelp(tr("Simulation time of the first step, in seconds"));
    start->SetChecker(time_check);
    start->SetCommitter([commit_experiment](const QString& text) {
        commit_experiment([value = OptionalText(text)](ssp::SsdExperiment& experiment) { experiment.start_time = value; }, tr("Set Start Time"), QStringLiteral("start_time"));
    });

    ValidatedLineEdit* stop = AddField(tr("End time (s)"), QStringLiteral("stop_time"), Text(document.experiment.stop_time.value_or(std::string())));
    stop->setPlaceholderText(tr("None: runs until stopped"));
    stop->SetHelp(tr("Simulation time at which the run ends, in seconds; empty to run until stopped"));
    stop->SetChecker(time_check);
    stop->SetCommitter([commit_experiment](const QString& text) {
        commit_experiment([value = OptionalText(text)](ssp::SsdExperiment& experiment) { experiment.stop_time = value; }, tr("Set End Time"), QStringLiteral("stop_time"));
    });

    auto* end_type = new QComboBox(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    end_type->setObjectName(QStringLiteral("end_type"));
    end_type->addItem(tr("End time"), static_cast<int>(cosim::EndType::kEndTime));
    end_type->addItem(tr("First component finishes"), static_cast<int>(cosim::EndType::kFirstComponent));
    end_type->setToolTip(tr("When the run ends: at the end time, or when the first component has finished"));
    const cosim::EndType current_end = document.experiment.end_type.value_or(cosim::EndType::kFirstComponent);
    end_type->setCurrentIndex(end_type->findData(static_cast<int>(current_end)));
    end_type->setEnabled(editable_);
    connect(end_type, &QComboBox::activated, this, [commit_experiment, end_type, current_end] {
        const auto chosen = static_cast<cosim::EndType>(end_type->currentData().toInt());
        if (chosen != current_end) {
            commit_experiment([chosen](ssp::SsdExperiment& experiment) { experiment.end_type = chosen; }, tr("Set End Type"), QString());
        }
    });
    AddRow(tr("End type"), end_type);

    // Stored in the SSD; a run starts with it. Not set: the playback bar's last choice applies.
    constexpr int kNotSet = -1;
    auto* pacing = new QComboBox(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    pacing->setObjectName(QStringLiteral("system_pacing"));
    pacing->addItem(tr("Not set"), kNotSet);
    pacing->addItem(tr("Real time"), static_cast<int>(cosim::PacingMode::kRealTimeLimited));
    pacing->addItem(tr("Unlimited"), static_cast<int>(cosim::PacingMode::kUnlimited));
    pacing->setToolTip(
        tr("The pacing a run of the system starts with in the GUI; not set: the last choice in the playback bar. Headless runs are unlimited unless the command line says "
           "otherwise."));
    const int current_pacing = document.experiment.pacing ? static_cast<int>(*document.experiment.pacing) : kNotSet;
    pacing->setCurrentIndex(pacing->findData(current_pacing));
    pacing->setEnabled(editable_);
    connect(pacing, &QComboBox::activated, this, [commit_experiment, pacing, current_pacing] {
        const int chosen = pacing->currentData().toInt();
        if (chosen == current_pacing) {
            return;
        }
        const std::optional<cosim::PacingMode> value = chosen == kNotSet ? std::nullopt : std::optional<cosim::PacingMode>(static_cast<cosim::PacingMode>(chosen));
        commit_experiment([value](ssp::SsdExperiment& experiment) { experiment.pacing = value; }, tr("Set Pacing"), QString());
    });
    AddRow(tr("Pacing"), pacing);

    // Sequential is the default and is not written to the file.
    auto* execution = new QComboBox(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    execution->setObjectName(QStringLiteral("system_execution"));
    execution->addItem(tr("Sequential"), static_cast<int>(cosim::ExecutionMode::kSequential));
    execution->addItem(tr("Parallel"), static_cast<int>(cosim::ExecutionMode::kParallel));
    execution->setToolTip(
        tr("Sequential: the FMUs of a time step run one after another. Parallel: FMUs that do not depend on each other run at the same time, each on a thread of "
           "its own; the results are the same. Choose Parallel only if the FMUs allow it; single FMUs can be excluded in their properties."));
    const cosim::ExecutionMode current_execution = document.experiment.execution.value_or(cosim::ExecutionMode::kSequential);
    execution->setCurrentIndex(execution->findData(static_cast<int>(current_execution)));
    execution->setEnabled(editable_);
    connect(execution, &QComboBox::activated, this, [commit_experiment, execution, current_execution] {
        const auto chosen = static_cast<cosim::ExecutionMode>(execution->currentData().toInt());
        if (chosen == current_execution) {
            return;
        }
        const std::optional<cosim::ExecutionMode> value = chosen == cosim::ExecutionMode::kSequential ? std::nullopt : std::optional<cosim::ExecutionMode>(chosen);
        commit_experiment([value](ssp::SsdExperiment& experiment) { experiment.execution = value; }, tr("Set Execution Mode"), QString());
    });
    AddRow(tr("Execution"), execution);
}

void PropertiesPanel::AddParallelExclusion(const ssp::SsdComponent& component) {
    auto* exclude = new QCheckBox(tr("Always step alone"), content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    exclude->setObjectName(QStringLiteral("exclude_from_parallel"));
    exclude->setToolTip(tr("In the parallel execution mode, step this FMU alone, never at the same time as another one, e.g. because it is not thread-safe"));
    exclude->setChecked(component.exclude_from_parallel);
    exclude->setEnabled(editable_);
    connect(exclude, &QCheckBox::clicked, this, [this, name = component.name](const bool checked) {
        Commit([name, checked](const ssp::SsdDocument& system) { return editor::SetExcludedFromParallelExecution(system, name, checked); },
               checked ? tr("Exclude %1 from Parallel Execution").arg(Text(name)) : tr("Include %1 in Parallel Execution").arg(Text(name)));
    });
    AddRow(tr("Parallel execution"), exclude);
}

void PropertiesPanel::AddNameField(const ssp::SsdComponent& component) {
    ValidatedLineEdit* name = AddField(tr("Name"), QStringLiteral("component_name"), Text(component.name));
    const std::string current = component.name;
    name->SetCommitter([this, current](const QString& text) {
        const std::string value = editor::Trimmed(text.toStdString());
        Commit([current, value](const ssp::SsdDocument& system) { return editor::Rename(system, current, value); }, tr("Rename %1").arg(Text(current)),
               QStringLiteral("component_name"));
    });
}

void PropertiesPanel::ShowComponent(const ssp::SsdDocument& document, const ssp::SsdComponent& component, const std::optional<editor::InterfaceResult>& result,
                                    const editor::InterfaceMap& interfaces, const std::vector<editor::SystemProblem>& problems) {
    Reset(Text(component.name), QStringLiteral("component:") + Text(component.name));
    AddNameField(component);
    // The name check needs the other names of the system.
    const auto system = std::make_shared<const ssp::SsdDocument>(document);
    Field(QStringLiteral("component_name"))->SetChecker([system, current = component.name](const QString& text) {
        const auto problem = editor::NameProblem(*system, editor::Trimmed(text.toStdString()), current);
        return problem ? Text(*problem) : QString();
    });
    AddProperty(tr("Kind"), Text(editor::KindName(component.kind)));
    const fmi::FmuInterface* fmu_interface = result && result->fmu_interface ? result->fmu_interface.get() : nullptr;
    if (component.kind == cosim::NodeKind::kFmu) {
        AddFmuRows(document, component, result);
        AddStepSize(component, fmu_interface);
        AddParallelExclusion(component);
    } else if (component.kind == cosim::NodeKind::kTracePlayer) {
        AddStepSize(component, nullptr);
    } else {
        AddProperty(tr("Step size"), Text(editor::RateText(component, nullptr)));
    }
    AddProblems(editor::ProblemsOfComponent(problems, component.name));

    switch (component.kind) {
        case cosim::NodeKind::kVisualizer:
            AddVisualizerRows(document, component, interfaces);
            ShowVisualizerInputs(document, component, interfaces);
            break;
        case cosim::NodeKind::kTraceWriter:
            AddTraceWriterRows(document, component);
            break;
        case cosim::NodeKind::kTracePlayer:
            AddTracePlayerRows(document, component);
            break;
        case cosim::NodeKind::kFmu:
            if (!result) {
                note_->setText(tr("Reading FMU..."));
                note_->show();
            } else if (fmu_interface == nullptr) {
                note_->setText(tr("The FMU cannot be read, so only the values set in the system are listed."));
                note_->show();
            }
            ShowParameters(component, result ? fmu_interface : nullptr);
            break;
    }
    RestoreFocus();
}

void PropertiesPanel::AddFmuRows(const ssp::SsdDocument& document, const ssp::SsdComponent& component, const std::optional<editor::InterfaceResult>& result) {
    const QString name = Text(component.name);
    auto* file = new QWidget(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    auto* file_layout = new QHBoxLayout(file);
    file_layout->setContentsMargins(0, 0, 0, 0);
    auto* file_name = new QLabel(QFileInfo(Text(component.source)).fileName(), file);
    file_name->setToolTip(Text(component.source));
    file_name->setTextInteractionFlags(Qt::TextSelectableByMouse);
    file_layout->addWidget(file_name, 1);
    auto* locate = new QPushButton(tr("Locate..."), file);
    locate->setObjectName(QStringLiteral("locate_fmu"));
    locate->setToolTip(tr("Choose the FMU file of this node, e.g. after it was moved"));
    locate->setEnabled(editable_);
    connect(locate, &QPushButton::clicked, this, [this, name] { emit LocateFmuRequested(name); });
    file_layout->addWidget(locate);
    AddRow(tr("FMU file"), file);

    const fmi::FmuInterface* fmu_interface = result && result->fmu_interface ? result->fmu_interface.get() : nullptr;
    if (result && fmu_interface == nullptr && !QFileInfo::exists(Text(component.source))) {
        AddProperty(tr("FMU"), tr("Not found. Locate the FMU or remove the node."));
    }
    if (fmu_interface == nullptr) {
        return;
    }
    AddProperty(tr("Model"), Text(fmu_interface->model_name), Text(fmu_interface->description));
    AddProperty(tr("FMI version"), FmiVersionText(fmu_interface->fmi_version));
    if (!fmu_interface->osi_version.empty()) {
        AddProperty(tr("OSI version"), Text(fmu_interface->osi_version));
    }
    if (!fmu_interface->generation_tool.empty()) {
        AddProperty(tr("Generated by"), Text(fmu_interface->generation_tool));
    }
    // The FMU was rebuilt with other ports; the SSD's ports stay until the user updates the node.
    const editor::InterfaceDiff diff = editor::CompareInterface(document, component.name, *fmu_interface);
    if (!diff.Changed()) {
        return;
    }
    QStringList changes;
    for (const ssp::SsdPort& port : diff.added) {
        changes << tr("new port %1").arg(Text(port.name));
    }
    for (const std::string& port : diff.removed) {
        changes << tr("port %1 removed").arg(Text(port));
    }
    if (!diff.dropped_connections.empty()) {
        changes << tr("%n connection(s) would be removed", nullptr, static_cast<int>(diff.dropped_connections.size()));
    }
    auto* update = new QWidget(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    auto* update_layout = new QHBoxLayout(update);
    update_layout->setContentsMargins(0, 0, 0, 0);
    auto* changed = new QLabel(tr("The FMU changed: %1.").arg(changes.join(QStringLiteral(", "))), update);
    changed->setWordWrap(true);
    update_layout->addWidget(changed, 1);
    auto* button = new QPushButton(tr("Update Node"), update);
    button->setObjectName(QStringLiteral("update_node"));
    button->setToolTip(tr("Take the ports of the FMU; connections of removed ports are removed"));
    button->setEnabled(editable_);
    connect(button, &QPushButton::clicked, this, [this, name] { emit UpdateNodeRequested(name); });
    update_layout->addWidget(button);
    AddRow(tr("Ports"), update);
}

void PropertiesPanel::AddStepSize(const ssp::SsdComponent& component, const fmi::FmuInterface* fmu_interface) {
    auto* row = new QWidget(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* rate = new QLabel(Text(editor::RateText(component, fmu_interface)), row);
    rate->setObjectName(QStringLiteral("step_rate"));
    auto* field = new ValidatedLineEdit(row);
    field->setObjectName(QStringLiteral("step_size"));
    field->SetCommittedText(Text(component.step_size.value_or(std::string())));
    field->setReadOnly(!editable_);
    const QString fmu_default = fmu_interface != nullptr && fmu_interface->default_step_size ? Text(*fmu_interface->default_step_size) : QString();
    if (component.kind == cosim::NodeKind::kTracePlayer) {
        field->setPlaceholderText(tr("Rate of the trace"));
        field->SetHelp(tr(R"(Seconds as a decimal or a fraction, e.g. "0.05" or "1/30"; empty to step at the interval of the trace's messages)"));
    } else {
        field->setPlaceholderText(fmu_default.isEmpty() ? tr("FMU default") : tr("%1 (default)").arg(fmu_default));
        field->SetHelp(tr(R"(Seconds as a decimal or a fraction, e.g. "0.05" or "1/30"; empty for the FMU's default)"));
    }
    field->SetChecker([](const QString& text) { return Text(editor::CheckStepSize(text.toStdString()).problem); });
    // The rate follows the text while it is typed.
    ssp::SsdComponent unset = component;
    unset.step_size.reset();
    const QString committed_rate = rate->text();
    const QString default_rate = Text(editor::RateText(unset, fmu_interface));
    connect(field, &QLineEdit::textChanged, rate, [field, rate, committed_rate, default_rate](const QString& text) {
        if (text == field->CommittedText()) {
            rate->setText(committed_rate);
            return;
        }
        const editor::StepSizeCheck check = editor::CheckStepSize(text.toStdString());
        if (!check.valid) {
            rate->clear();
        } else {
            rate->setText(check.rate.empty() ? default_rate : Text(check.rate));
        }
    });
    field->SetCommitter([this, name = component.name](const QString& text) {
        const std::string value = editor::Trimmed(text.toStdString());
        Commit([name, value](const ssp::SsdDocument& system) { return editor::SetStepSize(system, name, value); }, tr("Set Step Size of %1").arg(Text(name)),
               QStringLiteral("step_size"));
    });
    layout->addWidget(field, 1);
    layout->addWidget(rate);
    // The rate label is the first direct label child, which Property() reads.
    AddRow(tr("Step size"), row);
}

void PropertiesPanel::AddTraceWriterRows(const ssp::SsdDocument& document, const ssp::SsdComponent& writer) {
    auto* row = new QWidget(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* field = new ValidatedLineEdit(row);
    field->setObjectName(QStringLiteral("output_folder"));
    field->SetCommittedText(ParameterValue(writer, ssp::kTraceWriterOutputFolder));
    field->setReadOnly(!editable_);
    field->setPlaceholderText(tr("Not set: choose a folder"));
    field->SetHelp(tr("Folder the trace file is written to; saved relative to the system file"));
    const std::filesystem::path base = base_directory_;
    field->SetChecker([base](const QString& text) {
        const std::string trimmed = editor::Trimmed(text.toStdString());
        if (trimmed.empty() || editor::AbsolutePath(trimmed, base)) {
            return QString();
        }
        return tr("A relative folder needs a saved system; enter an absolute folder or save the system first.");
    });
    const std::string name = writer.name;
    const auto commit_folder = [this, name, base](const QString& text) {
        const std::string trimmed = editor::Trimmed(text.toStdString());
        const std::string folder = trimmed.empty() ? std::string() : editor::AbsolutePath(trimmed, base).value_or(trimmed);
        Commit([name, folder](const ssp::SsdDocument& system) { return editor::SetOutputFolder(system, name, folder); }, tr("Set Output Folder of %1").arg(Text(name)),
               QStringLiteral("output_folder"));
    };
    field->SetCommitter(commit_folder);
    auto* browse = new QPushButton(tr("Browse..."), row);
    browse->setObjectName(QStringLiteral("browse_output_folder"));
    browse->setEnabled(editable_);
    connect(browse, &QPushButton::clicked, this, [this, commit_folder, field] {
        if (!path_asker_) {
            return;
        }
        const QString start = field->text().isEmpty() ? Text(base_directory_.u8string()) : field->text();
        const QString folder = path_asker_(PathKind::kFolder, tr("Choose Output Folder"), start);
        if (!folder.isEmpty()) {
            commit_folder(folder);
        }
    });
    layout->addWidget(field, 1);
    layout->addWidget(browse);
    AddRow(tr("Output folder"), row);

    // Binary traces are the default and leave the parameter out of the file.
    auto* format = new QComboBox(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    format->setObjectName(QStringLiteral("format"));
    format->addItem(tr("Binary trace (.osi)"), static_cast<int>(osi::TraceFileFormat::kBinary));
    format->addItem(tr("Multi channel trace (.mcap)"), static_cast<int>(osi::TraceFileFormat::kMcap));
    format->setToolTip(tr("File format of the trace: a binary OSI trace (.osi), or an MCAP file with one OSI channel (.mcap)"));
    const std::optional<osi::TraceFileFormat> current_format = editor::TraceWriterFormat(writer);
    format->setCurrentIndex(current_format ? format->findData(static_cast<int>(*current_format)) : -1);
    format->setEnabled(editable_);
    connect(format, &QComboBox::activated, this, [this, name, format, current_format] {
        const auto chosen = static_cast<osi::TraceFileFormat>(format->currentData().toInt());
        if (chosen != current_format) {
            Commit([name, chosen](const ssp::SsdDocument& system) { return editor::SetTraceFormat(system, name, chosen); }, tr("Set Format of %1").arg(Text(name)),
                   QStringLiteral("format"));
        }
    });
    AddRow(tr("Format"), format);

    QString recorded = tr("Nothing: the input is not connected");
    for (const auto& connection : document.connections) {
        if (connection.to.node == writer.name) {
            recorded = Text(connection.from.node + "." + connection.from.port);
        }
    }
    AddProperty(tr("Records"), recorded);
}

void PropertiesPanel::AddTracePlayerRows(const ssp::SsdDocument& document, const ssp::SsdComponent& player) {
    auto* row = new QWidget(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* field = new ValidatedLineEdit(row);
    field->setObjectName(QStringLiteral("trace_file"));
    field->SetCommittedText(ParameterValue(player, ssp::kTracePlayerTraceFile));
    field->setReadOnly(!editable_);
    field->setPlaceholderText(tr("Not set: choose an .osi or .mcap trace"));
    field->SetHelp(tr("OSI trace file to play; saved relative to the system file"));
    const std::filesystem::path base = base_directory_;
    field->SetChecker([base](const QString& text) {
        const std::string trimmed = editor::Trimmed(text.toStdString());
        if (trimmed.empty() || editor::AbsolutePath(trimmed, base)) {
            return QString();
        }
        return tr("A relative path needs a saved system; enter an absolute path or save the system first.");
    });
    const std::string name = player.name;
    const auto commit_file = [this, name, base](const QString& text) {
        const std::string trimmed = editor::Trimmed(text.toStdString());
        const std::string file = trimmed.empty() ? std::string() : editor::AbsolutePath(trimmed, base).value_or(trimmed);
        Commit([name, file](const ssp::SsdDocument& system) { return editor::SetTraceFile(system, name, file); }, tr("Set Trace File of %1").arg(Text(name)),
               QStringLiteral("trace_file"));
    };
    field->SetCommitter(commit_file);
    auto* browse = new QPushButton(tr("Browse..."), row);
    browse->setObjectName(QStringLiteral("browse_trace_file"));
    browse->setEnabled(editable_);
    connect(browse, &QPushButton::clicked, this, [this, commit_file, field] {
        if (!path_asker_) {
            return;
        }
        const QString start = field->text().isEmpty() ? Text(base_directory_.u8string()) : field->text();
        const QString file = path_asker_(PathKind::kTrace, tr("Choose Trace File"), start);
        if (!file.isEmpty()) {
            commit_file(file);
        }
    });
    layout->addWidget(field, 1);
    layout->addWidget(browse);
    AddRow(tr("Trace file"), row);

    auto* channel = new ValidatedLineEdit(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    channel->setObjectName(QStringLiteral("channel"));
    channel->SetCommittedText(ParameterValue(player, ssp::kTracePlayerChannel));
    channel->setReadOnly(!editable_);
    channel->setPlaceholderText(tr("The only OSI channel"));
    channel->SetHelp(tr("Channel (topic) of an .mcap trace to play; empty if the file has one OSI channel"));
    channel->SetCommitter([this, name](const QString& text) {
        const std::string value = editor::Trimmed(text.toStdString());
        Commit([name, value](const ssp::SsdDocument& system) { return editor::SetTraceChannel(system, name, value); }, tr("Set Channel of %1").arg(Text(name)),
               QStringLiteral("channel"));
    });
    AddRow(tr("Channel"), channel);

    QStringList consumers;
    for (const auto& connection : document.connections) {
        if (connection.from.node == player.name) {
            consumers.append(Text(connection.to.node + "." + connection.to.port));
        }
    }
    AddProperty(tr("Plays to"), consumers.isEmpty() ? tr("Nobody: the output is not connected") : consumers.join(QStringLiteral(", ")));
}

void PropertiesPanel::AddVisualizerRows(const ssp::SsdDocument& document, const ssp::SsdComponent& visualizer, const editor::InterfaceMap& interfaces) {
    // The input whose ground truth the 3D view shows.
    auto* choice = new QWidget(content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    auto* choice_layout = new QVBoxLayout(choice);
    choice_layout->setContentsMargins(0, 0, 0, 0);
    const std::optional<std::string> ground_truth = editor::GroundTruthInput(document, visualizer, interfaces);
    const std::string name = visualizer.name;
    for (const auto& port : editor::PortViews(document, visualizer, interfaces)) {
        auto* radio = new QRadioButton(Text(port.name), choice);
        radio->setObjectName(QStringLiteral("ground_truth_") + Text(port.name));
        radio->setChecked(port.name == ground_truth);
        radio->setEnabled(editable_);
        radio->setToolTip(tr("Show the ground truth of this input's stream in the 3D view"));
        const std::string input = port.name;
        connect(radio, &QRadioButton::toggled, this, [this, name, input](const bool checked) {
            if (checked) {
                Commit([name, input](const ssp::SsdDocument& system) { return editor::SetGroundTruthInput(system, name, input); }, tr("Use as Ground-Truth Source"));
            }
        });
        choice_layout->addWidget(radio);
    }
    if (visualizer.ports.empty()) {
        choice_layout->addWidget(new QLabel(tr("No inputs yet: connect streams to the visualizer"), choice));
    }
    AddRow(tr("Ground truth"), choice);

    auto* record = new QPushButton(tr("Record All Visualized Streams"), content_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the form
    record->setObjectName(QStringLiteral("record_all"));
    record->setToolTip(tr("Add a trace writer for every stream the visualizer shows"));
    const bool has_inputs =
        std::any_of(document.connections.begin(), document.connections.end(), [&name](const ssp::SsdConnection& connection) { return connection.to.node == name; });
    record->setEnabled(editable_ && has_inputs);
    connect(record, &QPushButton::clicked, this, [this, name] { emit RecordAllRequested(Text(name)); });
    form_->addRow(record);
}

void PropertiesPanel::ShowParameters(const ssp::SsdComponent& component, const fmi::FmuInterface* fmu_interface) {
    std::vector<editor::ParameterRow> rows = editor::ParameterRows(component, fmu_interface);
    const bool empty = rows.empty();
    parameters_->SetRows(component.name, std::move(rows), base_directory_);
    parameters_->SetEditable(editable_);
    parameters_->show();
    filler_->hide();
    if (empty && note_->text().isEmpty()) {
        note_->setText(tr("No parameters."));
        note_->show();
    }
}

void PropertiesPanel::ShowVisualizerInputs(const ssp::SsdDocument& document, const ssp::SsdComponent& visualizer, const editor::InterfaceMap& interfaces) {
    for (const auto& port : editor::PortViews(document, visualizer, interfaces)) {
        auto* item = new QTreeWidgetItem(inputs_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the table
        item->setText(kNameColumn, port.ground_truth ? Text(port.name) + tr(" (ground truth)") : Text(port.name));
        for (const auto& connection : document.connections) {
            if (connection.to.node == visualizer.name && connection.to.port == port.name) {
                item->setText(kValueColumn, Text(connection.from.node + "." + connection.from.port));
            }
        }
        item->setText(kTypeColumn, Text(port.message_type));
        QFont font = inputs_->font();
        font.setBold(port.ground_truth);
        for (int column = 0; column < inputs_->columnCount(); ++column) {
            item->setFont(column, font);
        }
    }
    inputs_->show();
    filler_->hide();
}

void PropertiesPanel::ShowConnection(const ssp::SsdDocument& document, const std::size_t index, const editor::InterfaceMap& interfaces,
                                     const std::vector<editor::SystemProblem>& problems) {
    const cosim::ModelConnection& connection = document.connections.at(index);
    Reset(tr("Connection"), QStringLiteral("connection:") + QString::number(index));
    AddProperty(tr("From"), Text(connection.from.node + "." + connection.from.port));
    AddProperty(tr("To"), Text(connection.to.node + "." + connection.to.port));
    const std::string type = editor::PortMessageType(document, interfaces, connection.from);
    AddProperty(tr("Message type"), type.empty() ? tr("Unknown") : Text(type));
    AddProblems(editor::ProblemsOfConnection(problems, index));
    RestoreFocus();
}

}  // namespace vecosim::gui
