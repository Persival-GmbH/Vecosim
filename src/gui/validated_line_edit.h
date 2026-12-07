// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_VALIDATED_LINE_EDIT_H_
#define VECOSIM_GUI_VALIDATED_LINE_EDIT_H_

#include <functional>

#include <QLineEdit>
#include <QString>

namespace vecosim::gui {

/**
 * @brief A line edit of the properties panel that checks its text while it is typed and commits it on Enter or focus
 * loss.
 *
 * Text that the checker refuses is not committed: the field shows it in the error color of the design tokens (through
 * its palette, no style sheet) with the reason as tooltip, and keeps it until the user corrects it. Text equal to
 * the committed text is not committed again.
 */
class ValidatedLineEdit : public QLineEdit {
    Q_OBJECT

   public:
    /// Returns why a text cannot be committed; empty if it can.
    using Checker = std::function<QString(const QString& text)>;
    /// Commits a checked text.
    using Committer = std::function<void(const QString& text)>;

    /**
     * @brief Creates an empty field that accepts every text.
     * @param parent Optional Qt parent.
     */
    explicit ValidatedLineEdit(QWidget* parent = nullptr);

    /**
     * @brief Sets the check of the text; it runs at once and on every change.
     * @param checker The check; empty accepts every text.
     */
    void SetChecker(Checker checker);

    /**
     * @brief Sets what is done with a checked text on Enter or focus loss.
     * @param committer The function.
     */
    void SetCommitter(Committer committer);

    /**
     * @brief Shows a text that is the committed value, e.g. the value in the document.
     * @param text The text.
     */
    void SetCommittedText(const QString& text);

    /**
     * @brief Marks the text as not committable, e.g. after the edit was refused; cleared by the next change. The text
     * committed last counts as not committed.
     * @param problem The reason, shown as tooltip.
     */
    void MarkInvalid(const QString& problem);

    /**
     * @brief Sets the tooltip shown while the text is valid.
     * @param tool_tip The tooltip.
     */
    void SetHelp(const QString& tool_tip);

    /// @return Whether the text can be committed.
    [[nodiscard]] bool IsValid() const { return problem_.isEmpty(); }

    /// @return Why the text cannot be committed; empty if it can.
    [[nodiscard]] const QString& Problem() const { return problem_; }

    /// @return The text last committed or set with SetCommittedText().
    [[nodiscard]] const QString& CommittedText() const { return committed_; }

    /**
     * @brief Commits the text if it is valid and differs from the committed text, as on Enter.
     * @return True if it was committed.
     */
    bool Commit();

   protected:
    void changeEvent(QEvent* event) override;

   private:
    void Check();
    void UpdateLook();

    Checker checker_;
    Committer committer_;
    QString committed_;
    QString previous_;  ///< The committed text before the last Commit(), restored when that commit is refused.
    QString problem_;
    QString tool_tip_;            ///< The tooltip while the text is valid.
    bool updating_look_ = false;  ///< Set while the palette is changed, so that the change event does not recurse.
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_VALIDATED_LINE_EDIT_H_
