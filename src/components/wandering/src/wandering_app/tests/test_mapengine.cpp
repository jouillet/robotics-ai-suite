// Copyright (c) 2021 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

#include "mapenginetest.hpp"

TEST(MapEngineFrontierTest, selectsReachableFreeFrontier)
{
  constexpr uint32_t width = 20;
  constexpr uint32_t height = 20;
  auto map = std::make_shared<nav_msgs::msg::OccupancyGrid>();
  map->info.width = width;
  map->info.height = height;
  map->info.resolution = 0.1;
  map->data.assign(width * height, -1);
  for (uint32_t y = 3; y < 17; ++y) {
    for (uint32_t x = 3; x < 17; ++x) {
      map->data[y * width + x] = 0;
    }
  }
  map->data[10 * width + 13] = 20;

  MapEngine mapEngine(true, 0.1);
  mapEngine.mapCallback(map);
  geometry_msgs::msg::PoseStamped pose;
  pose.pose.position.x = 1.05;
  pose.pose.position.y = 1.05;
  ASSERT_TRUE(mapEngine.setRobotPose(pose));

  double x = 0.0;
  double y = 0.0;
  ASSERT_TRUE(mapEngine.getNextGoalCoord(x, y));

  uint32_t targetX = 0;
  uint32_t targetY = 0;
  ASSERT_TRUE(
    nav2_costmap_2d::Costmap2D(width, height, 0.1, 0.0, 0.0).worldToMap(x, y, targetX, targetY));
  EXPECT_EQ(map->data[targetY * width + targetX], 0);
}

TEST(MapEngineFrontierTest, escapesWhenRobotCellIsTemporarilyInscribedAndFindsReachableGoal)
{
  constexpr uint32_t width = 20;
  constexpr uint32_t height = 20;
  auto map = std::make_shared<nav_msgs::msg::OccupancyGrid>();
  map->info.width = width;
  map->info.height = height;
  map->info.resolution = 0.1;
  map->data.assign(width * height, -1);
  for (uint32_t y = 3; y < 17; ++y) {
    for (uint32_t x = 3; x < 17; ++x) {
      map->data[y * width + x] = 0;
    }
  }
  // Mark the robot's exact cell (10, 10) as inscribed/lethal (99)
  map->data[10 * width + 10] = 99;

  MapEngine mapEngine(true, 0.1);
  mapEngine.mapCallback(map);
  geometry_msgs::msg::PoseStamped pose;
  pose.pose.position.x = 1.05;
  pose.pose.position.y = 1.05;
  ASSERT_TRUE(mapEngine.setRobotPose(pose));

  double x = 0.0;
  double y = 0.0;
  ASSERT_TRUE(mapEngine.getNextGoalCoord(x, y));
  EXPECT_EQ(mapEngine.getLastSearchMethod(), "bfs_frontier");
}

TEST(MapEngineFrontierTest, respectsExplorationBoundsAndCoverage)
{
  constexpr uint32_t width = 20;
  constexpr uint32_t height = 20;
  auto map = std::make_shared<nav_msgs::msg::OccupancyGrid>();
  map->info.width = width;
  map->info.height = height;
  map->info.resolution = 0.1;
  map->data.assign(width * height, -1);
  for (uint32_t y = 3; y < 17; ++y) {
    for (uint32_t x = 3; x < 17; ++x) {
      map->data[y * width + x] = 0;
    }
  }

  MapEngine mapEngine(true, 0.1);
  mapEngine.setExplorationBounds(0.8, 1.3, 0.8, 1.3);
  ASSERT_TRUE(mapEngine.hasExplorationBounds());
  mapEngine.mapCallback(map);
  mapEngine.checkMapCoverage();
  // Inside [0.8, 1.3] x [0.8, 1.3], all cells are free (0), so unexplored should be 0%
  EXPECT_DOUBLE_EQ(mapEngine.getUnexploredPrstg(), 0.0);
  EXPECT_DOUBLE_EQ(mapEngine.getFreePrctg(), 100.0);

  // Expand bounds to include unknown border cells at x in [0.1, 1.3]
  mapEngine.setExplorationBounds(0.1, 1.3, 0.8, 1.3);
  mapEngine.checkMapCoverage();
  EXPECT_GT(mapEngine.getUnexploredPrstg(), 0.0);

  geometry_msgs::msg::PoseStamped pose;
  pose.pose.position.x = 1.05;
  pose.pose.position.y = 1.05;
  ASSERT_TRUE(mapEngine.setRobotPose(pose));

  double gx = 0.0;
  double gy = 0.0;
  while (mapEngine.getNextGoalCoord(gx, gy)) {
    EXPECT_TRUE(mapEngine.isWithinExplorationBounds(gx, gy));
    pose.pose.position.x = gx;
    pose.pose.position.y = gy;
    mapEngine.setRobotPose(pose);
  }
}

TEST_F(MapEngineTest, mapTest)
{
  path fileLocation = __FILE__;
  fileLocation = fileLocation.parent_path().string() + "/inputs/map.log";
  ASSERT_TRUE(testInit(fileLocation.string(), false));
  ASSERT_TRUE(testCoord());
  SUCCEED();
}

TEST_F(MapEngineTest, costmapTest)
{
  path fileLocation = __FILE__;
  fileLocation = fileLocation.parent_path().string() + "/inputs/costmap.log";
  ASSERT_TRUE(testInit(fileLocation.string(), true));
  ASSERT_TRUE(testCoord());
  SUCCEED();
}

TEST_F(MapEngineTest, costmapTestWithReset)
{
  path fileLocation = __FILE__;
  fileLocation = fileLocation.parent_path().string() + "/inputs/costmap.log";
  ASSERT_TRUE(testInit(fileLocation.string(), true));
  ASSERT_TRUE(testCoord());
  resetVisited();
  ASSERT_TRUE(testCoord());
  SUCCEED();
}

int main(int argc, char ** argv)
{
  ::testing::InitGoogleTest(&argc, argv);

  bool all_successful = RUN_ALL_TESTS();

  return all_successful;
}
