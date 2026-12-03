// SPDX-License-Identifier: Apache-2.0
/*
Copyright (C) 2026 Intel Corporation

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing,
software distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions
and limitations under the License.
*/
#ifndef WANDERING_APP__MAPENGINE_H_
#define WANDERING_APP__MAPENGINE_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "geometry_msgs/msg/point.hpp"
#include "geometry_msgs/msg/pose_stamped.hpp"
#include "nav2_costmap_2d/costmap_2d.hpp"
#include "nav_msgs/msg/occupancy_grid.hpp"

#define MOVEMENTS_COUNT 4
#define GRID_DIRECTION_COUNT 2 * MOVEMENTS_COUNT

class MapEngine
{
public:
  MapEngine(bool useCostMap, double robotRadius);
  ~MapEngine();
  bool init();
  void mapCallback(const nav_msgs::msg::OccupancyGrid::SharedPtr map);
  bool setRobotPose(const geometry_msgs::msg::PoseStamped pose);
  double getUnexploredPrstg() const;
  double getFreePrctg() const;
  double getOccupiedPrctg() const;
  void checkMapCoverage();
  bool getNextGoalCoord(double & x, double & y);
  void resetVisitedMap();
  bool shouldReset();
  bool isMapValid();
  void setExplorationBounds(double minX, double maxX, double minY, double maxY);
  void clearExplorationBounds();
  bool hasExplorationBounds() const;
  void getExplorationBounds(double & minX, double & maxX, double & minY, double & maxY) const;
  bool isWithinExplorationBounds(double x, double y) const;
  bool isCellWithinExplorationBounds(uint32_t i, uint32_t j) const;
  void unmarkVisitedWorldCoord(double x, double y);
  uint32_t getMapWidth() const;
  uint32_t getMapHeight() const;
  double getMapResolution() const;
  double getOriginX() const;
  double getOriginY() const;
  uint64_t getTotalCells() const;
  uint32_t getFreeCells() const;
  uint32_t getOccupiedCells() const;
  uint32_t getUnexploredCells() const;
  uint32_t getVisitedCellsCount() const;
  uint32_t getFrontierCellsCount() const;
  double getLastSearchMs() const;
  std::string getLastSearchMethod() const;

private:
  uint8_t moveToNearestUnknownCell(uint32_t & i, uint32_t & j, int thrI, int thrJ);
  void moveToFarestFreeCell(uint32_t & i, uint32_t & j, int thrI, int thrJ);
  bool exploreDirections(double & x, double & y, bool unknownArea);
  bool shouldMove(uint32_t targetI, uint32_t targetJ);
  bool getNextFreeCell(uint32_t & i, uint32_t & j);
  bool checkAreaForValue(uint32_t i, uint32_t j, uint32_t range, uint8_t value);
  bool findNextFrontier(uint32_t & i, uint32_t & j);
  bool findNearestTraversableCell(uint32_t & i, uint32_t & j) const;
  void markVisitedNeighborhood(uint32_t centerI, uint32_t centerJ, uint32_t radiusCells, bool val);
  bool isTraversable(uint32_t i, uint32_t j) const;
  bool isFrontier(uint32_t i, uint32_t j) const;
  uint32_t countUnknownNeighbours(uint32_t i, uint32_t j) const;
  void remapVisitedCells(
    const std::vector<bool> & previousVisitedMap, uint32_t previousWidth, uint32_t previousHeight,
    double previousResolution, double previousOriginX, double previousOriginY);
  bool isWithinCostmap(uint32_t i, uint32_t j, int thrI, int thrJ);
  void printMap();
  void updateMapInfo();

  nav_msgs::msg::OccupancyGrid::SharedPtr map_;
  nav2_costmap_2d::Costmap2D costmap_;
  geometry_msgs::msg::PoseStamped robotPose_;
  uint32_t robotIMapIndex_, robotJMapIndex_;
  double unexploredPrctg_;
  double freePrctg_;
  double occupiedPrctg_;
  double robotRadius_;
  uint8_t coordOffset_, robotRadiusCells_;
  std::vector<bool> visitedMap_;
  uint32_t logCounter;
  uint32_t logRate_;
  uint16_t mapPrintCounter_;
  bool useCostMap_, resetDone_, storeMapToFile_;
  bool hasBounds_;
  double boundMinX_, boundMaxX_, boundMinY_, boundMaxY_;
  uint64_t totalCellsCount_;
  uint32_t freeCellsCount_, occupiedCellsCount_, unexploredCellsCount_, frontierCellsCount_;
  double lastSearchMs_;
  std::string lastSearchMethod_;
  std::string movMethodNames_[MOVEMENTS_COUNT] = {"right", "up", "left", "down"};
  // (0, 1) -right, (0, -1) - left (-1, 0) - up (1, 0) - down
  int directions_[GRID_DIRECTION_COUNT] = {0, 1, -1, 0, 0, -1, 1, 0};
};

#endif  // WANDERING_APP__MAPENGINE_H_
