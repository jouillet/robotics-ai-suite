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

#include "MapEngine.h"

#include <stdio.h>

#include <chrono>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <queue>
#include <rclcpp/rclcpp.hpp>

#include "nav2_costmap_2d/cost_values.hpp"
#include "utils.h"  // NOLINT

using std::placeholders::_1;

static const std::array<uint8_t, 256> costs_mapping = occup_cost_mapping();

MapEngine::MapEngine(bool useCostMap, double robotRadius)
: robotIMapIndex_(0),
  robotJMapIndex_(0),
  unexploredPrctg_(0),
  freePrctg_(0),
  occupiedPrctg_(0),
  robotRadius_(robotRadius),
  coordOffset_(0),
  robotRadiusCells_(0),
  logCounter(0),
  logRate_(256),
  mapPrintCounter_(0),
  useCostMap_(useCostMap),
  resetDone_(false),
  storeMapToFile_(false),
  hasBounds_(false),
  boundMinX_(0.0),
  boundMaxX_(0.0),
  boundMinY_(0.0),
  boundMaxY_(0.0),
  totalCellsCount_(0),
  freeCellsCount_(0),
  occupiedCellsCount_(0),
  unexploredCellsCount_(0),
  frontierCellsCount_(0),
  lastSearchMs_(0.0),
  lastSearchMethod_("idle")
{
  this->map_ = std::make_shared<nav_msgs::msg::OccupancyGrid>();
}

MapEngine::~MapEngine() { this->printMap(); }

bool MapEngine::init()
{
  if (!this->isMapValid()) {
    return false;
  }

  this->checkMapCoverage();

  return true;
}

void MapEngine::mapCallback(const nav_msgs::msg::OccupancyGrid::SharedPtr map)
{
  this->map_ = map;
  this->updateMapInfo();
}

void MapEngine::updateMapInfo()
{
  uint64_t mapSize = (uint64_t)this->map_->info.width * (uint64_t)this->map_->info.height;
  if (this->visitedMap_.size() != mapSize) {
    this->visitedMap_.resize(mapSize, false);
  }
  uint32_t diffThr = 20;
  if (
    this->map_->info.width < this->costmap_.getSizeInCellsX() &&
    this->map_->info.height < this->costmap_.getSizeInCellsY()) {
    RCLCPP_WARN(
      rclcpp::get_logger("wandering_mapper"),
      "Received map update with smaller dimensions %dx%d, compared to %dx%d.",
      this->map_->info.width, this->map_->info.height, this->costmap_.getSizeInCellsX(),
      this->costmap_.getSizeInCellsY());
    if (
      (this->costmap_.getSizeInCellsX() - this->map_->info.width) > diffThr &&
      (this->costmap_.getSizeInCellsY() - this->map_->info.height) > diffThr) {
      RCLCPP_WARN(rclcpp::get_logger("wandering_mapper"), "Will reset visited places...");
      this->resetVisitedMap();
      this->resetDone_ = true;
    }
  }

  auto * mutex = this->costmap_.getMutex();
  std::lock_guard<std::recursive_mutex> lock(*mutex);

  this->costmap_.resizeMap(
    this->map_->info.width, this->map_->info.height, this->map_->info.resolution,
    this->map_->info.origin.position.x, this->map_->info.origin.position.y);

  uint8_t * costmap_data = this->costmap_.getCharMap();
  for (uint64_t i = 0; i < mapSize; i++) {
    uint8_t cell_cost = static_cast<uint8_t>(this->map_->data[i]);
    costmap_data[i] = costs_mapping[cell_cost];
  }

  this->robotRadiusCells_ = this->costmap_.cellDistance(this->robotRadius_);
  this->coordOffset_ = this->costmap_.cellDistance(2 * this->robotRadius_);
}

bool MapEngine::checkAreaForValue(uint32_t i, uint32_t j, uint32_t range, uint8_t value)
{
  uint8_t * costmap_data = this->costmap_.getCharMap();
  for (uint32_t k = (i - range); k < (i + range); k++) {
    for (uint32_t l = (j - range); l < (j + range); l++) {
      uint32_t index = this->costmap_.getIndex(k, l);
      if (!this->useCostMap_) {
        if (this->visitedMap_[index] || costmap_data[index] != value) {
          return false;
        }
      } else {
        if (
          this->visitedMap_[index] ||
          costmap_data[index] > nav2_costmap_2d::INSCRIBED_INFLATED_OBSTACLE) {
          return false;
        }
      }
    }
  }

  return true;
}

/*
    Print map values as well as visited places map.
    Mostly for debugging purpose.
*/
void MapEngine::printMap()
{
  if (!this->storeMapToFile_) {
    return;
  }

  using std::endl;
  using std::ofstream;
  using std::right;
  using std::setw;

  std::string mapFilename = "map" + std::to_string(this->mapPrintCounter_) + ".log";
  std::string visitedFilename = "visited" + std::to_string(this->mapPrintCounter_) + ".log";
  ofstream mapfp;
  ofstream visitedMapFp;
  mapfp.open(mapFilename);
  if (!mapfp.is_open()) {
    return;
  }

  visitedMapFp.open(visitedFilename);
  if (!visitedMapFp.is_open()) {
    mapfp.close();
    return;
  }

  for (uint32_t i = 0; i < this->costmap_.getSizeInCellsY(); i++) {
    mapfp << "[" << right << setw(4) << i << "]";
    visitedMapFp << "[" << right << setw(4) << i << "]";
    for (uint32_t j = 0; j < this->costmap_.getSizeInCellsX(); j++) {
      uint32_t index = this->costmap_.getIndex(i, j);
      mapfp << right << setw(3) << this->map_->data[index];
      visitedMapFp << right << setw(3) << (this->visitedMap_[index] ? 1 : 0);
    }
    mapfp << endl;
    visitedMapFp << endl;
  }
  mapfp.close();
  visitedMapFp.close();
  this->mapPrintCounter_++;
}

bool MapEngine::getNextFreeCell(uint32_t & i, uint32_t & j)
{
  const uint32_t width = this->costmap_.getSizeInCellsX();
  const uint32_t height = this->costmap_.getSizeInCellsY();
  if (width == 0 || height == 0) {
    return false;
  }
  auto * mutex = this->costmap_.getMutex();
  std::lock_guard<std::recursive_mutex> lock(*mutex);
  uint32_t startI = this->robotIMapIndex_;
  uint32_t startJ = this->robotJMapIndex_;
  if (!this->findNearestTraversableCell(startI, startJ)) {
    return false;
  }
  const uint32_t boxSize = this->robotRadiusCells_;
  std::vector<bool> visited(width * height, false);
  std::queue<std::pair<uint32_t, uint32_t>> cells;
  cells.emplace(startI, startJ);
  visited[this->costmap_.getIndex(startI, startJ)] = true;

  while (!cells.empty()) {
    const auto [cellI, cellJ] = cells.front();
    cells.pop();
    const uint32_t index = this->costmap_.getIndex(cellI, cellJ);
    if (
      !this->visitedMap_[index] && this->isCellWithinExplorationBounds(cellI, cellJ) &&
      this->shouldMove(cellI, cellJ) && cellI >= boxSize && cellJ >= boxSize &&
      cellI + boxSize < width && cellJ + boxSize < height &&
      this->checkAreaForValue(cellI, cellJ, boxSize, nav2_costmap_2d::FREE_SPACE)) {
      this->visitedMap_[index] = true;
      i = cellI;
      j = cellJ;
      RCLCPP_INFO(rclcpp::get_logger("wandering_mapper"), "Free cell found (%d, %d).", i, j);
      return true;
    }

    static constexpr int directions[][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (const auto & direction : directions) {
      const int nextI = static_cast<int>(cellI) + direction[0];
      const int nextJ = static_cast<int>(cellJ) + direction[1];
      if (
        nextI < 0 || nextJ < 0 || nextI >= static_cast<int>(width) ||
        nextJ >= static_cast<int>(height)) {
        continue;
      }
      const uint32_t nextIndex = this->costmap_.getIndex(nextI, nextJ);
      if (
        !visited[nextIndex] && this->isTraversable(nextI, nextJ) &&
        this->isCellWithinExplorationBounds(nextI, nextJ)) {
        visited[nextIndex] = true;
        cells.emplace(nextI, nextJ);
      }
    }
  }

  return false;
}

bool MapEngine::isMapValid()
{
  if (this->map_->info.width == 0 && this->map_->info.height == 0) {
    return false;
  }

  return true;
}

bool MapEngine::setRobotPose(const geometry_msgs::msg::PoseStamped pose)
{
  this->robotPose_ = pose;
  bool shouldLog = (0 % this->logRate_) == 0;
  RCLCPP_INFO_EXPRESSION(
    rclcpp::get_logger("wandering_mapper"), shouldLog, "Current pose: (%f, %f), orientation %f.",
    this->robotPose_.pose.position.x, this->robotPose_.pose.position.y,
    this->robotPose_.pose.orientation.w);

  if (!this->costmap_.worldToMap(
        this->robotPose_.pose.position.x, this->robotPose_.pose.position.y, this->robotIMapIndex_,
        this->robotJMapIndex_)) {
    RCLCPP_WARN(rclcpp::get_logger("wandering_mapper"), "Robot pose out of bounds!");
    return false;
  }

  this->visitedMap_[this->costmap_.getIndex(this->robotIMapIndex_, this->robotJMapIndex_)] = true;

  return true;
}

double MapEngine::getUnexploredPrstg() const { return this->unexploredPrctg_; }

double MapEngine::getFreePrctg() const { return this->freePrctg_; }

double MapEngine::getOccupiedPrctg() const { return this->occupiedPrctg_; }

void MapEngine::setExplorationBounds(double minX, double maxX, double minY, double maxY)
{
  if (minX >= maxX || minY >= maxY) {
    return;
  }
  this->boundMinX_ = minX;
  this->boundMaxX_ = maxX;
  this->boundMinY_ = minY;
  this->boundMaxY_ = maxY;
  this->hasBounds_ = true;
}

void MapEngine::clearExplorationBounds() { this->hasBounds_ = false; }

bool MapEngine::hasExplorationBounds() const { return this->hasBounds_; }

void MapEngine::getExplorationBounds(
  double & minX, double & maxX, double & minY, double & maxY) const
{
  minX = this->boundMinX_;
  maxX = this->boundMaxX_;
  minY = this->boundMinY_;
  maxY = this->boundMaxY_;
}

bool MapEngine::isWithinExplorationBounds(double x, double y) const
{
  if (!this->hasBounds_) {
    return true;
  }
  return x >= this->boundMinX_ && x <= this->boundMaxX_ && y >= this->boundMinY_ &&
         y <= this->boundMaxY_;
}

bool MapEngine::isCellWithinExplorationBounds(uint32_t i, uint32_t j) const
{
  if (!this->hasBounds_) {
    return true;
  }
  double x = 0.0;
  double y = 0.0;
  this->costmap_.mapToWorld(i, j, x, y);
  return this->isWithinExplorationBounds(x, y);
}

void MapEngine::markVisitedNeighborhood(
  uint32_t centerI, uint32_t centerJ, uint32_t radiusCells, bool val)
{
  const uint32_t width = this->costmap_.getSizeInCellsX();
  const uint32_t height = this->costmap_.getSizeInCellsY();
  if (width == 0 || height == 0) {
    return;
  }
  const int r = static_cast<int>(radiusCells);
  const int rSq = r * r;
  for (int dy = -r; dy <= r; ++dy) {
    for (int dx = -r; dx <= r; ++dx) {
      if (dx * dx + dy * dy > rSq) {
        continue;
      }
      const int nx = static_cast<int>(centerI) + dx;
      const int ny = static_cast<int>(centerJ) + dy;
      if (nx < 0 || ny < 0 || nx >= static_cast<int>(width) || ny >= static_cast<int>(height)) {
        continue;
      }
      const uint32_t idx =
        this->costmap_.getIndex(static_cast<uint32_t>(nx), static_cast<uint32_t>(ny));
      if (idx < this->visitedMap_.size()) {
        this->visitedMap_[idx] = val;
      }
    }
  }
}

void MapEngine::unmarkVisitedWorldCoord(double x, double y)
{
  uint32_t i = 0;
  uint32_t j = 0;
  if (this->costmap_.worldToMap(x, y, i, j)) {
    const uint32_t clearRadius = this->useCostMap_ ? 1U : 0U;
    this->markVisitedNeighborhood(i, j, clearRadius, false);
  }
}

void MapEngine::checkMapCoverage()
{
  if (!this->isMapValid()) {
    return;
  }

  bool shouldLog = (this->logCounter % this->logRate_) == 0;
  RCLCPP_INFO_EXPRESSION(
    rclcpp::get_logger("wandering_mapper"), shouldLog, "Map W: %d H: %d", this->map_->info.width,
    this->map_->info.height);
  RCLCPP_INFO_EXPRESSION(
    rclcpp::get_logger("wandering_mapper"), shouldLog, "Origin position %f %f",
    this->costmap_.getOriginX(), this->costmap_.getOriginY());
  RCLCPP_INFO_EXPRESSION(
    rclcpp::get_logger("wandering_mapper"), shouldLog, "Resolution %f",
    this->costmap_.getResolution());
  uint32_t unexplored = 0;
  uint32_t freeSpace = 0;
  uint32_t occupiedSpace = 0;
  uint32_t frontiers = 0;
  uint64_t total = 0;
  const uint32_t width = this->map_->info.width;
  const uint32_t height = this->map_->info.height;
  for (uint32_t j = 0; j < height; j++) {
    for (uint32_t i = 0; i < width; i++) {
      if (this->hasBounds_ && !this->isCellWithinExplorationBounds(i, j)) {
        continue;
      }
      total++;
      const uint64_t idx = static_cast<uint64_t>(j) * width + i;
      const uint8_t cost_val = this->costmap_.getCharMap()[idx];
      if (this->map_->data[idx] == -1 || cost_val == nav2_costmap_2d::NO_INFORMATION) {
        unexplored++;
      } else if (
        this->map_->data[idx] >= 100 || cost_val >= nav2_costmap_2d::INSCRIBED_INFLATED_OBSTACLE) {
        occupiedSpace++;
      } else {
        freeSpace++;
        if (this->isTraversable(i, j) && this->isFrontier(i, j)) {
          frontiers++;
        }
      }
    }
  }
  if (total == 0) {
    total = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
  }
  this->totalCellsCount_ = total;
  this->freeCellsCount_ = freeSpace;
  this->occupiedCellsCount_ = occupiedSpace;
  this->unexploredCellsCount_ = unexplored;
  this->frontierCellsCount_ = frontiers;
  this->unexploredPrctg_ = (static_cast<double>(unexplored) / static_cast<double>(total)) * 100;
  this->freePrctg_ = (static_cast<double>(freeSpace) / static_cast<double>(total)) * 100;
  this->occupiedPrctg_ = (static_cast<double>(occupiedSpace) / static_cast<double>(total)) * 100;

  RCLCPP_INFO_EXPRESSION(
    rclcpp::get_logger("wandering_mapper"), shouldLog,
    "Space: Free: %.0f%%, Occupied: %.0f%%, Unexplored: %.0f%%", this->freePrctg_,
    this->occupiedPrctg_, this->unexploredPrctg_);
  RCLCPP_INFO_EXPRESSION(
    rclcpp::get_logger("wandering_mapper"), shouldLog, "Robot cell distance %d",
    this->coordOffset_);
  this->logCounter++;
}

/*
    Move robot in one of the four directions(left, right, up, down)
    based on either farest free cell or nearest unkown cell.
*/
bool MapEngine::exploreDirections(double & x, double & y, bool unknownArea)
{
  uint8_t counter = 0;
  for (auto & movement : this->movMethodNames_) {
    uint32_t i = this->robotIMapIndex_;
    uint32_t j = this->robotJMapIndex_;
    bool foundCell = false;
    uint8_t directionIndex = counter * 2;
    if (unknownArea) {
      if (
        this->moveToNearestUnknownCell(
          i, j, this->directions_[directionIndex], this->directions_[directionIndex + 1]) ==
        nav2_costmap_2d::NO_INFORMATION) {
        foundCell = this->isCellWithinExplorationBounds(i, j);
      }
    } else {
      this->moveToFarestFreeCell(
        i, j, this->directions_[directionIndex], this->directions_[directionIndex + 1]);
      if (this->shouldMove(i, j) && this->isCellWithinExplorationBounds(i, j)) {
        foundCell = true;
      }
    }
    if (foundCell) {
      uint32_t index = this->costmap_.getIndex(i, j);
      if (!this->visitedMap_[index]) {
        this->visitedMap_[index] = true;
        this->costmap_.mapToWorld(i, j, x, y);
        RCLCPP_INFO(
          rclcpp::get_logger("wandering_mapper"), "Move %s at (%d, %d), with coord (%f, %f).",
          movement.c_str(), i, j, x, y);
        return true;
      }
    }
    counter++;
  }

  return false;
}

bool MapEngine::getNextGoalCoord(double & x, double & y)
{
  const auto searchStart = std::chrono::steady_clock::now();
  if (!this->isMapValid()) {
    this->lastSearchMs_ = 0.0;
    this->lastSearchMethod_ = "invalid_map";
    return false;
  }

  uint32_t i = this->robotIMapIndex_;
  uint32_t j = this->robotJMapIndex_;
  if (this->findNextFrontier(i, j)) {
    this->costmap_.mapToWorld(i, j, x, y);
    this->lastSearchMs_ =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - searchStart)
        .count();
    this->lastSearchMethod_ = "bfs_frontier";
    RCLCPP_INFO(
      rclcpp::get_logger("wandering_mapper"),
      "Moving to frontier at (%d, %d), with coord (%f, %f).", i, j, x, y);
    return true;
  }

  RCLCPP_INFO(rclcpp::get_logger("wandering_mapper"), "Finding the farest free cell...");
  if (this->exploreDirections(x, y, false)) {
    this->lastSearchMs_ =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - searchStart)
        .count();
    this->lastSearchMethod_ = "directional_free";
    return true;
  }

  RCLCPP_INFO(
    rclcpp::get_logger("wandering_mapper"),
    "Farest free non-visited cell not found! Trying to explore "
    "unknown space...");
  if (this->exploreDirections(x, y, true)) {
    this->lastSearchMs_ =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - searchStart)
        .count();
    this->lastSearchMethod_ = "directional_unknown";
    return true;
  }

  RCLCPP_INFO(
    rclcpp::get_logger("wandering_mapper"),
    "Did not find unknown space cell. Trying to find any free "
    "non-visited cell...");
  i = this->robotIMapIndex_;
  j = this->robotJMapIndex_;
  if (!this->getNextFreeCell(i, j)) {
    this->lastSearchMs_ =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - searchStart)
        .count();
    this->lastSearchMethod_ = "exhausted";
    RCLCPP_WARN(rclcpp::get_logger("wandering_mapper"), "Did not find next coordinates!");
    this->printMap();
    return false;
  }

  this->costmap_.mapToWorld(i, j, x, y);
  this->lastSearchMs_ =
    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - searchStart)
      .count();
  this->lastSearchMethod_ = "grid_scan_free";
  RCLCPP_INFO(
    rclcpp::get_logger("wandering_mapper"), "Moving robot at (%d, %d), with coord (%f, %f).", i, j,
    x, y);

  return true;
}

uint32_t MapEngine::getMapWidth() const { return this->costmap_.getSizeInCellsX(); }

uint32_t MapEngine::getMapHeight() const { return this->costmap_.getSizeInCellsY(); }

double MapEngine::getMapResolution() const { return this->costmap_.getResolution(); }

double MapEngine::getOriginX() const { return this->costmap_.getOriginX(); }

double MapEngine::getOriginY() const { return this->costmap_.getOriginY(); }

uint64_t MapEngine::getTotalCells() const { return this->totalCellsCount_; }

uint32_t MapEngine::getFreeCells() const { return this->freeCellsCount_; }

uint32_t MapEngine::getOccupiedCells() const { return this->occupiedCellsCount_; }

uint32_t MapEngine::getUnexploredCells() const { return this->unexploredCellsCount_; }

uint32_t MapEngine::getVisitedCellsCount() const
{
  uint32_t count = 0;
  for (bool v : this->visitedMap_) {
    if (v) {
      count++;
    }
  }
  return count;
}

uint32_t MapEngine::getFrontierCellsCount() const { return this->frontierCellsCount_; }

double MapEngine::getLastSearchMs() const { return this->lastSearchMs_; }

std::string MapEngine::getLastSearchMethod() const { return this->lastSearchMethod_; }

bool MapEngine::findNearestTraversableCell(uint32_t & i, uint32_t & j) const
{
  const uint32_t width = this->costmap_.getSizeInCellsX();
  const uint32_t height = this->costmap_.getSizeInCellsY();
  if (width == 0 || height == 0 || i >= width || j >= height) {
    return false;
  }
  if (this->isTraversable(i, j)) {
    return true;
  }
  const int maxRadius = static_cast<int>(std::max<uint32_t>(4, 2 * this->robotRadiusCells_));
  double bestDistSq = std::numeric_limits<double>::max();
  uint32_t bestI = i;
  uint32_t bestJ = j;
  bool found = false;
  for (int dy = -maxRadius; dy <= maxRadius; ++dy) {
    for (int dx = -maxRadius; dx <= maxRadius; ++dx) {
      const int nx = static_cast<int>(i) + dx;
      const int ny = static_cast<int>(j) + dy;
      if (nx < 0 || ny < 0 || nx >= static_cast<int>(width) || ny >= static_cast<int>(height)) {
        continue;
      }
      if (this->isTraversable(static_cast<uint32_t>(nx), static_cast<uint32_t>(ny))) {
        const double distSq = static_cast<double>(dx * dx + dy * dy);
        if (distSq < bestDistSq) {
          bestDistSq = distSq;
          bestI = static_cast<uint32_t>(nx);
          bestJ = static_cast<uint32_t>(ny);
          found = true;
        }
      }
    }
  }
  if (found) {
    i = bestI;
    j = bestJ;
  }
  return found;
}

bool MapEngine::findNextFrontier(uint32_t & i, uint32_t & j)
{
  const uint32_t width = this->costmap_.getSizeInCellsX();
  const uint32_t height = this->costmap_.getSizeInCellsY();
  if (width == 0 || height == 0) {
    return false;
  }

  auto * mutex = this->costmap_.getMutex();
  std::lock_guard<std::recursive_mutex> lock(*mutex);
  uint32_t startI = i;
  uint32_t startJ = j;
  if (!this->findNearestTraversableCell(startI, startJ)) {
    return false;
  }
  std::vector<bool> visited(width * height, false);
  std::queue<std::pair<uint32_t, uint32_t>> cells;
  cells.emplace(startI, startJ);
  visited[this->costmap_.getIndex(startI, startJ)] = true;

  while (!cells.empty()) {
    const auto [cellI, cellJ] = cells.front();
    cells.pop();
    const uint32_t index = this->costmap_.getIndex(cellI, cellJ);
    if (
      !this->visitedMap_[index] && this->isCellWithinExplorationBounds(cellI, cellJ) &&
      this->shouldMove(cellI, cellJ) && this->isFrontier(cellI, cellJ)) {
      // Collect local connected frontier segment (up to 7 cells) and pick the
      // lowest-cost (highest-clearance from walls/obstacles) cell in the segment.
      uint32_t bestI = cellI;
      uint32_t bestJ = cellJ;
      uint8_t bestCost = this->costmap_.getCost(cellI, cellJ);
      static constexpr int kNeigh8[][2] = {{1, 0}, {-1, 0}, {0, 1},  {0, -1},
                                           {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
      for (const auto & d : kNeigh8) {
        const int ni = static_cast<int>(cellI) + d[0];
        const int nj = static_cast<int>(cellJ) + d[1];
        if (ni < 0 || nj < 0 || ni >= static_cast<int>(width) || nj >= static_cast<int>(height)) {
          continue;
        }
        const uint32_t uNi = static_cast<uint32_t>(ni);
        const uint32_t uNj = static_cast<uint32_t>(nj);
        const uint32_t nIdx = this->costmap_.getIndex(uNi, uNj);
        if (
          !this->visitedMap_[nIdx] && this->isTraversable(uNi, uNj) &&
          this->isCellWithinExplorationBounds(uNi, uNj) && this->shouldMove(uNi, uNj) &&
          this->isFrontier(uNi, uNj)) {
          const uint8_t c = this->costmap_.getCost(uNi, uNj);
          if (c < bestCost) {
            bestCost = c;
            bestI = uNi;
            bestJ = uNj;
          }
        }
      }
      const uint32_t markRadius = this->useCostMap_ ? 1U : 0U;
      this->markVisitedNeighborhood(bestI, bestJ, markRadius, true);
      i = bestI;
      j = bestJ;
      return true;
    }

    static constexpr int directions[][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (const auto & direction : directions) {
      const int nextI = static_cast<int>(cellI) + direction[0];
      const int nextJ = static_cast<int>(cellJ) + direction[1];
      if (
        nextI < 0 || nextJ < 0 || nextI >= static_cast<int>(width) ||
        nextJ >= static_cast<int>(height)) {
        continue;
      }

      const uint32_t nextIndex = this->costmap_.getIndex(nextI, nextJ);
      if (
        !visited[nextIndex] && this->isTraversable(nextI, nextJ) &&
        this->isCellWithinExplorationBounds(nextI, nextJ)) {
        visited[nextIndex] = true;
        cells.emplace(nextI, nextJ);
      }
    }
  }

  return false;
}

bool MapEngine::isTraversable(uint32_t i, uint32_t j) const
{
  return this->costmap_.getCost(i, j) < nav2_costmap_2d::INSCRIBED_INFLATED_OBSTACLE;
}

bool MapEngine::isFrontier(uint32_t i, uint32_t j) const
{
  return this->countUnknownNeighbours(i, j) > 0;
}

uint32_t MapEngine::countUnknownNeighbours(uint32_t i, uint32_t j) const
{
  const uint32_t width = this->costmap_.getSizeInCellsX();
  const uint32_t height = this->costmap_.getSizeInCellsY();
  uint32_t unknownNeighbours = 0;
  static constexpr int directions[][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  for (const auto & direction : directions) {
    const int neighbourI = static_cast<int>(i) + direction[0];
    const int neighbourJ = static_cast<int>(j) + direction[1];
    if (
      neighbourI >= 0 && neighbourJ >= 0 && neighbourI < static_cast<int>(width) &&
      neighbourJ < static_cast<int>(height) &&
      this->costmap_.getCost(neighbourI, neighbourJ) == nav2_costmap_2d::NO_INFORMATION) {
      unknownNeighbours++;
    }
  }

  return unknownNeighbours;
}

/*
    Try to find and move to uknown are cell.
    New unknown cell will be added only if it is
    further than robot radius.
*/
uint8_t MapEngine::moveToNearestUnknownCell(uint32_t & i, uint32_t & j, int thrI, int thrJ)
{
  while (isWithinCostmap(i, j, thrI, thrJ)) {
    const uint8_t value = this->costmap_.getCost(i, j);
    if (value < nav2_costmap_2d::INSCRIBED_INFLATED_OBSTACLE) {
      i += thrI;
      j += thrJ;
      continue;
    }
    if (value == nav2_costmap_2d::NO_INFORMATION && !this->shouldMove(i, j)) {
      i += thrI;
      j += thrJ;
      continue;
    }

    return value;
  }

  return 0;
}

void MapEngine::resetVisitedMap()
{
  uint64_t size = this->visitedMap_.size();
  this->visitedMap_.clear();
  this->visitedMap_.resize(size, false);
}

bool MapEngine::shouldReset()
{
  if (this->resetDone_) {
    this->resetDone_ = false;
    return true;
  }

  return false;
}

/*
    Check if robot should move to target cell.
    If target cell is too close (less than robot size),
    then the move should not happen.
*/
bool MapEngine::shouldMove(uint32_t targetI, uint32_t targetJ)
{
  // Avoiding integer overflow/underflow
  uint32_t iDiff =
    std::max(targetI, this->robotIMapIndex_) - std::min(targetI, this->robotIMapIndex_);
  uint32_t jDiff =
    std::max(targetJ, this->robotJMapIndex_) - std::min(targetJ, this->robotJMapIndex_);
  if (iDiff <= this->coordOffset_ && jDiff <= this->coordOffset_) {
    return false;
  }

  return true;
}

void MapEngine::moveToFarestFreeCell(uint32_t & i, uint32_t & j, int thrI, int thrJ)
{
  while (this->isWithinCostmap(i, j, thrI, thrJ)) {
    if (this->costmap_.getCost(i, j) >= nav2_costmap_2d::INSCRIBED_INFLATED_OBSTACLE) {
      return;
    }

    i += thrI;
    j += thrJ;
  }
}

/*
    If cell is within the costmap size.
*/
bool MapEngine::isWithinCostmap(uint32_t i, uint32_t j, int thrI, int thrJ)
{
  if (
    i <= (this->costmap_.getSizeInCellsX() - abs(thrI)) &&
    j <= (this->costmap_.getSizeInCellsY() - abs(thrJ)) && i >= abs(thrI) && j >= abs(thrJ)) {
    return this->isCellWithinExplorationBounds(i, j);
  }

  return false;
}
