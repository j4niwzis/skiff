// Messages coming into mux's timeline as it is put together: a window of a
// list, its rows coming in moving -- each seen whole in the end.
#include "skiff/named.h"
import std;
import skia;
import splice;
import gtest;
import skiff.scene;
import skiff.model;
import skiff.bind;
import skiff.compose;
import skiff.nodes;
import skiff.paint;

#include "gtest/gtest-macros.h"

#include "compose_common.inc"
#include "arriving_window.inc"
#include "arriving_marks.inc"

namespace {
using namespace window_arrive_quiet;

TEST(ArrivingWindow, OneComesByTheRefreshAlone) {
  EXPECT_TRUE(whole(arrived<ArrivingWindow, window_arrive::MakeArriving>({4}, 30)));
}
TEST(ArrivingWindow, TwoComeCloseTogether) {
  EXPECT_TRUE(whole(arrived<ArrivingWindow, window_arrive::MakeArriving>({4, 5}, 2)));
}
TEST(ArrivingWindow, OneComesAFrameAfterAnother) {
  EXPECT_TRUE(whole(arrived<ArrivingWindow, window_arrive::MakeArriving>({4, 5}, 1)));
}
TEST(ArrivingWindow, ManyComeAtOnce) {
  EXPECT_TRUE(whole(arrived<ArrivingWindow, window_arrive::MakeArriving>({9}, 30)));
}
TEST(ArrivingWindow, RecordedOneComesByTheRefreshAlone) {
  EXPECT_TRUE(whole(arrived<RecordedWindow, MakeArrivingRecorded>({4}, 30)));
}
TEST(ArrivingWindow, RecordedTwoComeCloseTogether) {
  EXPECT_TRUE(whole(arrived<RecordedWindow, MakeArrivingRecorded>({4, 5}, 2)));
}
TEST(ArrivingWindow, RecordedOneComesEachFrame) {
  EXPECT_TRUE(whole(arrived<RecordedWindow, MakeArrivingRecorded>({4, 5, 6, 7, 8}, 1)));
}

TEST(ArrivingWindow, MarkedOneComes) {
  EXPECT_TRUE(whole(window_arrive_marks::arrived_marked({4}, 30, true)));
}
TEST(ArrivingWindow, MarkedOneComesUndrained) {
  EXPECT_TRUE(whole(window_arrive_marks::arrived_marked({4}, 30, false)));
}
TEST(ArrivingWindow, MarkedTwoComeCloseTogether) {
  EXPECT_TRUE(whole(window_arrive_marks::arrived_marked({4, 5}, 2, true)));
}
TEST(ArrivingWindow, MarkedOneComesEachFrame) {
  EXPECT_TRUE(whole(window_arrive_marks::arrived_marked({4, 5, 6, 7, 8}, 1, true)));
}
}  // namespace
