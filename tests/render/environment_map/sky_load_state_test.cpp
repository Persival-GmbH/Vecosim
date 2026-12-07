// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/environment_map/sky_load_state.h"

#include <vector>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

// Runs a complete successful load of a sky, as the renderer does once its background read has finished.
std::optional<SkyType> Load(SkyLoadState& state, const SkyType sky) {
    state.BeginLoad(sky);
    EXPECT_TRUE(state.FinishLoad());
    return state.MarkLoaded(sky);
}

TEST(SkyLoadStateTest, NothingIsLoadedInitially) {
    const SkyLoadState state;

    EXPECT_TRUE(state.Loaded().empty());
    EXPECT_FALSE(state.IsLoading());
    EXPECT_TRUE(state.NeedsLoad(SkyType::kClear));
    EXPECT_FALSE(state.IsLoaded(SkyType::kClear));
    EXPECT_TRUE(state.IsAwaited(SkyType::kClear));
    EXPECT_FALSE(state.SkyToShow(SkyType::kClear, std::nullopt).has_value());
}

TEST(SkyLoadStateTest, ASkyBeingLoadedIsPendingAndNotLoadedAgain) {
    SkyLoadState state;

    state.BeginLoad(SkyType::kClear);

    EXPECT_TRUE(state.IsLoading());
    EXPECT_EQ(state.Loading(), SkyType::kClear);
    EXPECT_FALSE(state.NeedsLoad(SkyType::kClear)) << "the running load is not begun twice";
    EXPECT_TRUE(state.IsAwaited(SkyType::kClear)) << "the caller keeps drawing while it loads";
    EXPECT_FALSE(state.SkyToShow(SkyType::kClear, std::nullopt).has_value()) << "nothing to show yet";
}

TEST(SkyLoadStateTest, AFinishedLoadIsShownAndNotLoadedAgain) {
    SkyLoadState state;
    state.BeginLoad(SkyType::kClear);

    EXPECT_TRUE(state.FinishLoad());
    EXPECT_FALSE(state.MarkLoaded(SkyType::kClear).has_value());

    EXPECT_FALSE(state.IsLoading());
    EXPECT_FALSE(state.NeedsLoad(SkyType::kClear));
    EXPECT_TRUE(state.IsLoaded(SkyType::kClear));
    EXPECT_FALSE(state.IsAwaited(SkyType::kClear));
    EXPECT_EQ(state.SkyToShow(SkyType::kClear, std::nullopt), SkyType::kClear);
}

// A broken installation must be reported once, not on every frame.
TEST(SkyLoadStateTest, AFailedSkyIsNotRetriedAndNotAwaited) {
    SkyLoadState state;
    state.BeginLoad(SkyType::kPartiallyCloudy);
    EXPECT_TRUE(state.FinishLoad());

    state.MarkFailed(SkyType::kPartiallyCloudy);

    EXPECT_FALSE(state.NeedsLoad(SkyType::kPartiallyCloudy));
    EXPECT_FALSE(state.IsLoaded(SkyType::kPartiallyCloudy));
    EXPECT_FALSE(state.IsAwaited(SkyType::kPartiallyCloudy)) << "a failed sky must not keep the caller redrawing";
    EXPECT_TRUE(state.IsFailed(SkyType::kPartiallyCloudy));
    EXPECT_TRUE(state.NeedsLoad(SkyType::kClear)) << "other skies are still tried";
}

TEST(SkyLoadStateTest, ThePreviousSkyIsShownWhileTheRequestedOneLoads) {
    SkyLoadState state;
    Load(state, SkyType::kClear);

    state.BeginLoad(SkyType::kFullyClouded);

    EXPECT_EQ(state.SkyToShow(SkyType::kFullyClouded, SkyType::kClear), SkyType::kClear);
    EXPECT_TRUE(state.IsAwaited(SkyType::kFullyClouded));
    EXPECT_TRUE(state.IsLoaded(SkyType::kClear)) << "beginning another load keeps the cached sky";
}

TEST(SkyLoadStateTest, NoSkyIsShownIfTheRequestedOneFailed) {
    SkyLoadState state;
    Load(state, SkyType::kClear);
    state.BeginLoad(SkyType::kFullyClouded);
    EXPECT_TRUE(state.FinishLoad());

    state.MarkFailed(SkyType::kFullyClouded);

    EXPECT_FALSE(state.SkyToShow(SkyType::kFullyClouded, SkyType::kClear).has_value());
}

TEST(SkyLoadStateTest, SwitchingWhileLoadingWaitsForTheRunningLoad) {
    SkyLoadState state;
    state.BeginLoad(SkyType::kClear);

    // The user picks another sky while the first one loads: it needs a load, but only one runs at a time.
    EXPECT_TRUE(state.NeedsLoad(SkyType::kFullyClouded));
    EXPECT_TRUE(state.IsLoading());
    EXPECT_TRUE(state.IsAwaited(SkyType::kFullyClouded));

    EXPECT_TRUE(state.FinishLoad());
    state.MarkLoaded(SkyType::kClear);
    EXPECT_FALSE(state.IsLoading());
    EXPECT_TRUE(state.NeedsLoad(SkyType::kFullyClouded)) << "the next load can begin now";
    EXPECT_EQ(state.SkyToShow(SkyType::kFullyClouded, std::nullopt), std::nullopt);
}

TEST(SkyLoadStateTest, SwitchingBackToACachedSkyIsInstant) {
    SkyLoadState state;
    Load(state, SkyType::kClear);
    state.MarkShown(SkyType::kClear);
    Load(state, SkyType::kFullyClouded);
    state.MarkShown(SkyType::kFullyClouded);

    EXPECT_FALSE(state.NeedsLoad(SkyType::kClear));
    EXPECT_FALSE(state.IsAwaited(SkyType::kClear));
    EXPECT_EQ(state.SkyToShow(SkyType::kClear, SkyType::kFullyClouded), SkyType::kClear);
}

TEST(SkyLoadStateTest, SwitchingBackWhileAnotherSkyLoadsShowsTheCachedSky) {
    SkyLoadState state;
    Load(state, SkyType::kClear);
    state.BeginLoad(SkyType::kFullyClouded);

    EXPECT_EQ(state.SkyToShow(SkyType::kClear, SkyType::kClear), SkyType::kClear);
    EXPECT_FALSE(state.IsAwaited(SkyType::kClear));
}

TEST(SkyLoadStateTest, TheLeastRecentlyShownSkyIsEvicted) {
    SkyLoadState state;
    Load(state, SkyType::kClear);
    Load(state, SkyType::kPartiallyCloudy);
    state.MarkShown(SkyType::kClear);  // the clear sky is shown again, so the partially cloudy one is the oldest

    const auto evicted = Load(state, SkyType::kFullyClouded);

    EXPECT_EQ(evicted, SkyType::kPartiallyCloudy);
    EXPECT_EQ(state.Loaded(), (std::vector<SkyType> {SkyType::kFullyClouded, SkyType::kClear}));
    EXPECT_TRUE(state.NeedsLoad(SkyType::kPartiallyCloudy));
}

TEST(SkyLoadStateTest, SettingTheDirectoryRetriesFailedSkiesAndDropsTheLoadedOnes) {
    SkyLoadState state;
    Load(state, SkyType::kClear);
    state.MarkFailed(SkyType::kFullyClouded);

    state.SetDirectory("/opt/vecosim/assets/sky");

    EXPECT_EQ(state.Directory(), std::filesystem::path("/opt/vecosim/assets/sky"));
    EXPECT_TRUE(state.Loaded().empty());
    EXPECT_TRUE(state.NeedsLoad(SkyType::kClear));
    EXPECT_TRUE(state.NeedsLoad(SkyType::kFullyClouded));
}

TEST(SkyLoadStateTest, ALoadRunningWhileTheDirectoryChangesIsStale) {
    SkyLoadState state;
    state.BeginLoad(SkyType::kClear);

    state.SetDirectory("/other/sky");

    EXPECT_FALSE(state.FinishLoad()) << "the result belongs to the old directory";
    EXPECT_FALSE(state.IsLoading());
    EXPECT_TRUE(state.NeedsLoad(SkyType::kClear)) << "it is loaded again from the new directory";
}

TEST(SkyLoadStateTest, ACanceledLoadIsBegunAgain) {
    SkyLoadState state;
    state.BeginLoad(SkyType::kClear);

    state.CancelLoad();

    EXPECT_FALSE(state.IsLoading());
    EXPECT_TRUE(state.NeedsLoad(SkyType::kClear));
    EXPECT_FALSE(state.FinishLoad()) << "nothing was running any more";
}

TEST(SkyLoadStateTest, ForgettingTheLoadedSkiesKeepsTheFailures) {
    SkyLoadState state;
    Load(state, SkyType::kClear);
    state.MarkFailed(SkyType::kFullyClouded);

    state.ForgetLoaded();

    EXPECT_TRUE(state.NeedsLoad(SkyType::kClear));
    EXPECT_FALSE(state.NeedsLoad(SkyType::kFullyClouded));
}

// Formerly only one sky was held, and switching released it before the next one was loaded; now the previous sky
// stays cached, so a failing switch does not lose it.
TEST(SkyLoadStateTest, PreviousSkyStaysCachedAfterAnotherSkyFailed) {
    SkyLoadState state;
    Load(state, SkyType::kClear);

    state.BeginLoad(SkyType::kPartiallyCloudy);
    EXPECT_TRUE(state.FinishLoad());
    state.MarkFailed(SkyType::kPartiallyCloudy);

    EXPECT_TRUE(state.IsLoaded(SkyType::kClear));
    EXPECT_FALSE(state.NeedsLoad(SkyType::kClear));
    EXPECT_FALSE(state.NeedsLoad(SkyType::kPartiallyCloudy));
}

TEST(SkyLoadStateTest, ASkyThatFailsAfterLoadingIsNoLongerLoaded) {
    SkyLoadState state;
    Load(state, SkyType::kClear);

    state.MarkFailed(SkyType::kClear);

    EXPECT_FALSE(state.IsLoaded(SkyType::kClear));
    EXPECT_FALSE(state.NeedsLoad(SkyType::kClear));
}

TEST(SkyLoadStateTest, MarkingAnUncachedSkyAsShownChangesNothing) {
    SkyLoadState state;
    Load(state, SkyType::kClear);

    state.MarkShown(SkyType::kFullyClouded);

    EXPECT_EQ(state.Loaded(), std::vector<SkyType> {SkyType::kClear});
}

}  // namespace
}  // namespace vecosim::render
