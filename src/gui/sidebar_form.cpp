// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/sidebar_form.h"

#include <algorithm>

#include <QAbstractButton>
#include <QComboBox>
#include <QEvent>
#include <QFontMetrics>
#include <QGridLayout>
#include <QLabel>
#include <QSizePolicy>
#include <QWidget>

#include "gui/design_tokens.h"

namespace vecosim::gui::sidebar_form {

namespace {

int Characters(const QWidget& widget, const int count) { return widget.fontMetrics().averageCharWidth() * count; }

constexpr const char* kFullTextProperty = "vecosim_full_text";
constexpr const char* kElidedProperty = "vecosim_elided";

// A text shown literally by a button: "&" would mark a mnemonic.
QString Literal(QString text) { return text.replace(QLatin1Char('&'), QStringLiteral("&&")); }

// The text a button shows, without the doubled "&" of Literal().
QString Shown(const QAbstractButton& button) { return QString(button.text()).replace(QStringLiteral("&&"), QStringLiteral("&")); }

// Elides the full text of a button to the button's width.
void Elide(QAbstractButton& button) {
    // Until a layout has given the button its width, the width is Qt's default and says nothing about the room there is.
    if (!button.testAttribute(Qt::WA_Resized)) {
        return;
    }
    const QString full = button.property(kFullTextProperty).toString();
    // The room of the text is the button's width less what it needs besides the text (indicator, arrow, margins).
    const int chrome = button.sizeHint().width() - button.fontMetrics().horizontalAdvance(Shown(button));
    const QString elided = Literal(button.fontMetrics().elidedText(full, Qt::ElideMiddle, std::max(0, button.width() - chrome)));
    if (elided != button.text()) {
        button.setText(elided);
    }
}

// Elides the text of its button again whenever the button is resized or its font changes.
class TextElider : public QObject {
   public:
    explicit TextElider(QAbstractButton* button) : QObject(button), button_(button) { button->installEventFilter(this); }

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == button_ && (event->type() == QEvent::Resize || event->type() == QEvent::FontChange)) {
            Elide(*button_);
        }
        return QObject::eventFilter(watched, event);
    }

   private:
    QAbstractButton* button_;
};

}  // namespace

int SidebarWidth(const QWidget& widget) { return Characters(widget, design_tokens::kSidebarWidthCharacters); }

int LabelColumnWidth(const QWidget& widget) { return Characters(widget, design_tokens::kSidebarLabelCharacters); }

QGridLayout* CreateNestedForm(QWidget* parent) {
    auto* form = new QGridLayout(parent);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(design_tokens::kFormColumnSpacing);
    form->setVerticalSpacing(design_tokens::kFormRowSpacing);
    form->setColumnMinimumWidth(kLabelColumn, LabelColumnWidth(*parent));
    form->setColumnStretch(kLabelColumn, 0);
    form->setColumnStretch(kFieldColumn, 1);
    return form;
}

QGridLayout* CreateForm(QWidget* parent) {
    QGridLayout* form = CreateNestedForm(parent);
    form->setContentsMargins(0, design_tokens::kFormSectionMargin, 0, design_tokens::kFormSectionMargin);
    return form;
}

QLabel* Label(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setWordWrap(true);
    // Exactly the column's width, so that a long label wraps instead of widening its section.
    label->setFixedWidth(LabelColumnWidth(*parent));
    return label;
}

void FitToColumn(QComboBox* box) {
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumContentsLength(design_tokens::kComboMinimumCharacters);
    box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void AddRow(QGridLayout* form, const int row, const QString& label, QWidget* field) {
    if (!label.isEmpty()) {
        form->addWidget(Label(label, form->parentWidget()), row, kLabelColumn);
    }
    form->addWidget(field, row, kFieldColumn);
}

void SetElidedText(QAbstractButton* button, const QString& text) {
    if (button->toolTip().isEmpty() || button->toolTip() == button->property(kFullTextProperty).toString()) {
        button->setToolTip(text);
    }
    if (button->accessibleName().isEmpty() || button->accessibleName() == button->property(kFullTextProperty).toString()) {
        button->setAccessibleName(text);  // not the elided text
    }
    button->setProperty(kFullTextProperty, text);
    button->setText(Literal(text));
    // The text does not set the button's minimum width: the layout gives it the width there is.
    QSizePolicy policy = button->sizePolicy();
    policy.setHorizontalPolicy(QSizePolicy::Ignored);
    button->setSizePolicy(policy);
    if (!button->property(kElidedProperty).toBool()) {
        button->setProperty(kElidedProperty, true);
        new TextElider(button);  // NOLINT(cppcoreguidelines-owning-memory): owned by the button through Qt
    }
    Elide(*button);
}

bool IsElided(const QAbstractButton& button) { return button.property(kElidedProperty).toBool(); }

}  // namespace vecosim::gui::sidebar_form
