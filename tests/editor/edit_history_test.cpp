// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/edit_history.h"

#include <string>

#include <gtest/gtest.h>

namespace vecosim::editor {
namespace {

ssp::SsdDocument Named(const std::string& name) {
    ssp::SsdDocument document;
    document.name = name;
    return document;
}

TEST(EditHistoryTest, StartsUnmodifiedWithNothingToUndoOrRedo) {
    EditHistory history(Named("a"));
    EXPECT_FALSE(history.IsModified());
    EXPECT_FALSE(history.UndoLabel());
    EXPECT_FALSE(history.RedoLabel());
    EXPECT_FALSE(history.Undo());
    EXPECT_FALSE(history.Redo());
    EXPECT_EQ(history.Current().name, "a");
}

TEST(EditHistoryTest, UndoAndRedoReturnIdenticalDocuments) {
    EditHistory history(Named("a"));
    ssp::SsdDocument second = Named("b");
    second.experiment.stop_time = "10";
    ASSERT_TRUE(history.Apply(second, "Rename"));
    ASSERT_TRUE(history.Apply(Named("c"), "Rename again"));
    EXPECT_EQ(history.UndoLabel(), "Rename again");

    ASSERT_TRUE(history.Undo());
    EXPECT_TRUE(history.Current() == second);
    EXPECT_EQ(history.UndoLabel(), "Rename");
    EXPECT_EQ(history.RedoLabel(), "Rename again");
    ASSERT_TRUE(history.Undo());
    EXPECT_TRUE(history.Current() == Named("a"));
    ASSERT_TRUE(history.Redo());
    EXPECT_TRUE(history.Current() == second);
    ASSERT_TRUE(history.Redo());
    EXPECT_TRUE(history.Current() == Named("c"));
    EXPECT_FALSE(history.Redo());
}

TEST(EditHistoryTest, AnEditWithoutChangeIsNotRecorded) {
    EditHistory history(Named("a"));
    EXPECT_FALSE(history.Apply(Named("a"), "Nothing"));
    EXPECT_FALSE(history.UndoLabel());
    EXPECT_FALSE(history.IsModified());
}

TEST(EditHistoryTest, ANewEditDiscardsTheRedoSteps) {
    EditHistory history(Named("a"));
    history.Apply(Named("b"), "B");
    history.Undo();
    history.Apply(Named("c"), "C");
    EXPECT_FALSE(history.RedoLabel());
    history.Undo();
    EXPECT_EQ(history.Current().name, "a");
}

TEST(EditHistoryTest, EditsWithTheSameMergeKeyAreOneStep) {
    // One drag is one undo step.
    EditHistory history(Named("a"));
    history.Apply(Named("x1"), "Move", "move:1");
    history.Apply(Named("x2"), "Move", "move:1");
    history.Apply(Named("x3"), "Move", "move:1");
    EXPECT_EQ(history.Current().name, "x3");
    history.Undo();
    EXPECT_EQ(history.Current().name, "a");
    EXPECT_FALSE(history.UndoLabel());
}

TEST(EditHistoryTest, OtherKeysNoKeyAndUndoEndAMergedStep) {
    EditHistory history(Named("a"));
    history.Apply(Named("b"), "Move", "move:1");
    history.Apply(Named("c"), "Move", "move:2");
    history.Apply(Named("d"), "Rename");
    history.Apply(Named("e"), "Rename");  // no key: never merged
    history.Undo();
    history.Apply(Named("f"), "Rename", "move:2");  // after an undo, a key does not merge with the step before
    EXPECT_EQ(history.UndoLabel(), "Rename");
    history.Undo();
    EXPECT_EQ(history.Current().name, "d");
    history.Undo();
    EXPECT_EQ(history.Current().name, "c");
    history.Undo();
    EXPECT_EQ(history.Current().name, "b");
}

TEST(EditHistoryTest, IsUnmodifiedAfterSavingAndAfterUndoingBackToTheSavedState) {
    EditHistory history(Named("a"));
    history.Apply(Named("b"), "B");
    EXPECT_TRUE(history.IsModified());
    history.MarkClean();
    EXPECT_FALSE(history.IsModified());
    history.Apply(Named("c"), "C");
    EXPECT_TRUE(history.IsModified());
    history.Undo();
    EXPECT_FALSE(history.IsModified());
    history.Undo();
    EXPECT_TRUE(history.IsModified());
    history.Redo();
    EXPECT_FALSE(history.IsModified());
}

TEST(EditHistoryTest, ASavedStateThatIsUndoneAndReplacedStaysModified) {
    EditHistory history(Named("a"));
    history.Apply(Named("b"), "B");
    history.MarkClean();
    history.Undo();
    history.Apply(Named("c"), "C");
    EXPECT_TRUE(history.IsModified());
    history.Undo();
    EXPECT_TRUE(history.IsModified());  // "a" was never saved
}

TEST(EditHistoryTest, AMergeKeyDoesNotChangeTheSavedState) {
    EditHistory history(Named("a"));
    history.Apply(Named("b"), "Move", "move:1");
    history.MarkClean();
    history.Apply(Named("c"), "Move", "move:1");
    EXPECT_TRUE(history.IsModified());
    history.Undo();
    EXPECT_EQ(history.Current().name, "b");
    EXPECT_FALSE(history.IsModified());
}

TEST(EditHistoryTest, ADragBackToItsStartIsNoStep) {
    EditHistory history(Named("a"));
    history.Apply(Named("b"), "B");
    history.Apply(Named("c"), "Move", "move:1");
    history.Apply(Named("b"), "Move", "move:1");
    EXPECT_EQ(history.UndoLabel(), "B");
    EXPECT_EQ(history.Current().name, "b");
}

TEST(EditHistoryTest, KeepsAtMostTheMaximumNumberOfSteps) {
    EditHistory history(Named("start"));
    history.MarkClean();
    for (std::size_t step = 0; step <= kMaxUndoSteps; ++step) {
        history.Apply(Named(std::to_string(step)), "Step");
    }
    std::size_t undone = 0;
    while (history.Undo()) {
        ++undone;
    }
    EXPECT_EQ(undone, kMaxUndoSteps);
    EXPECT_EQ(history.Current().name, "0");  // "start" was dropped,
    EXPECT_TRUE(history.IsModified());       // and with it the saved state.
}

}  // namespace
}  // namespace vecosim::editor
