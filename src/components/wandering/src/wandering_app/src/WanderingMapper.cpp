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

#include "WanderingMapper.h"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <std_msgs/msg/string.hpp>
#include <vector>

#include "diagnostic_msgs/msg/diagnostic_status.hpp"
#include "diagnostic_msgs/msg/key_value.hpp"
#include "geometry_msgs/msg/point.hpp"
#include "nav2_util/robot_utils.hpp"

#define FULL_ROTATION 360
#define ANGLE_SPEED 30
#define UNEXPLORED_MAP_GOAL 30
#define MIN_ROBOT_RADIUS 0.001
#define MAX_ROBOT_RADIUS 10.0

using std::placeholders::_1;
using std::placeholders::_2;
using namespace std::chrono_literals;

WanderingMapper::WanderingMapper()
: Node("wandering_mapper"),
  initialized_(false),
  transform_tolerance_(0.5),
  robotRadius_(0.177),
  unexploredGoalPct_(UNEXPLORED_MAP_GOAL),
  exploreBoundHalfExtent_(0.0),
  activeGoalX_(0.0),
  activeGoalY_(0.0),
  global_frame_("map"),
  robot_base_frame_("base_link"),
  occupancyGridTopic_("/map"),
  costMapTopic_("/global_costmap/costmap"),
  useCostmap_(true),
  shouldStop_(false),
  initRotate_(false),
  shouldResetAll_(false),
  shouldPauseWandering_(false),
  enableInitialRotation_(false),
  resetHistoryOnPause_(false),
  returningHome_(false),
  manualGoalActive_(false),
  retryWaitUntil_(0, 0, RCL_ROS_TIME)
{
  rclcpp::QoS map_qos(10);  // initialize to default

  this->declare_parameter("robot_radius", 0.177);
  this->get_parameter("robot_radius", this->robotRadius_);
  RCLCPP_INFO(this->get_logger(), "Robot radius set to: %f\n", this->robotRadius_);
  this->declare_parameter("enable_initial_rotation", false);
  this->get_parameter("enable_initial_rotation", this->enableInitialRotation_);
  RCLCPP_INFO(
    this->get_logger(), "Enable initial rotation: %s\n",
    this->enableInitialRotation_ ? "enabled" : "disabled");

  this->declare_parameter("global_frame", this->global_frame_);
  this->get_parameter("global_frame", this->global_frame_);
  this->declare_parameter("robot_base_frame", this->robot_base_frame_);
  this->get_parameter("robot_base_frame", this->robot_base_frame_);
  this->declare_parameter("transform_tolerance", this->transform_tolerance_);
  this->get_parameter("transform_tolerance", this->transform_tolerance_);
  this->declare_parameter("use_costmap", this->useCostmap_);
  this->get_parameter("use_costmap", this->useCostmap_);
  this->declare_parameter("occupancy_grid_topic", this->occupancyGridTopic_);
  this->get_parameter("occupancy_grid_topic", this->occupancyGridTopic_);
  this->declare_parameter("cost_map_topic", this->costMapTopic_);
  this->get_parameter("cost_map_topic", this->costMapTopic_);
  this->declare_parameter("unexplored_map_goal", this->unexploredGoalPct_);
  this->get_parameter("unexplored_map_goal", this->unexploredGoalPct_);
  this->declare_parameter("reset_history_on_pause", this->resetHistoryOnPause_);
  this->get_parameter("reset_history_on_pause", this->resetHistoryOnPause_);
  this->declare_parameter("start_paused", this->shouldPauseWandering_);
  this->get_parameter("start_paused", this->shouldPauseWandering_);
  this->declare_parameter("explore_bound_half_extent_m", this->exploreBoundHalfExtent_);
  this->get_parameter("explore_bound_half_extent_m", this->exploreBoundHalfExtent_);
  std::vector<double> initial_bounds;
  this->declare_parameter("explore_bounds", initial_bounds);
  this->get_parameter("explore_bounds", initial_bounds);

  this->mapEngine_ = std::make_shared<MapEngine>(this->useCostmap_, this->robotRadius_);
  if (initial_bounds.size() == 4) {
    this->mapEngine_->setExplorationBounds(
      initial_bounds[0], initial_bounds[1], initial_bounds[2], initial_bounds[3]);
  }
  this->goalCatcher_ = std::make_shared<GoalCatcher>(
    this, this->global_frame_, this->robot_base_frame_, this->robotRadius_);

  if (this->useCostmap_) {
    costMapSubscription_ = this->create_subscription<nav_msgs::msg::OccupancyGrid>(
      this->costMapTopic_, map_qos,
      std::bind(&MapEngine::mapCallback, this->mapEngine_, std::placeholders::_1));
  } else {
    mapSubscription_ = this->create_subscription<nav_msgs::msg::OccupancyGrid>(
      this->occupancyGridTopic_, map_qos,
      std::bind(&MapEngine::mapCallback, this->mapEngine_, std::placeholders::_1));
  }

  poseSubscription_ = this->create_subscription<geometry_msgs::msg::PoseStamped>(
    "/wander/to", 1, std::bind(&WanderingMapper::goToLocation, this, _1));

  pauseWanderingSubscription = this->create_subscription<std_msgs::msg::Bool>(
    "/wander/pause_wandering", 1, std::bind(&WanderingMapper::pauseWanderingCallback, this, _1));

  boundsSubscription_ = this->create_subscription<std_msgs::msg::Float64MultiArray>(
    "/wander/set_bounds", 1, std::bind(&WanderingMapper::setBoundsCallback, this, _1));

  returnHomeService_ = this->create_service<std_srvs::srv::Trigger>(
    "/wander/return_home", std::bind(&WanderingMapper::handleReturnHome, this, _1, _2));

  resetHistoryService_ = this->create_service<std_srvs::srv::Trigger>(
    "/wander/reset_history", std::bind(&WanderingMapper::handleResetHistory, this, _1, _2));

  statusPublisher_ =
    this->create_publisher<diagnostic_msgs::msg::DiagnosticArray>("/wander/status", 1);

  this->tf_ = std::make_shared<tf2_ros::Buffer>(this->get_clock());
  this->tf_->setUsingDedicatedThread(true);
  this->listener_ = std::make_shared<tf2_ros::TransformListener>(*tf_, this, false);

  if (this->robotRadius_ < MIN_ROBOT_RADIUS || this->robotRadius_ > MAX_ROBOT_RADIUS) {
    RCLCPP_ERROR(this->get_logger(), "Robot radius has invalid value! %f", this->robotRadius_);
    throw std::range_error("Invalid Robot radius size!");
  }
  this->timer_ = this->create_wall_timer(100ms, std::bind(&WanderingMapper::timerCallback, this));
}

WanderingMapper::~WanderingMapper()
{
  RCLCPP_INFO(this->get_logger(), "Wandering mapper destructor");
}

void WanderingMapper::timerCallback()
{
  if (!this->initialized_) {
    this->initialized_ = this->init();
    if (this->initialized_) {
      RCLCPP_INFO(this->get_logger(), "Wandering initialization done!");
    }
    this->publishStatus();
    return;
  }

  if (!this->goalCatcher_->isMoving()) {
    this->returningHome_ = false;
    this->manualGoalActive_ = false;
  }

  if (!this->shouldPauseWandering_) {
    if (!this->initRotate_) {
      if (this->enableInitialRotation_) {
        RCLCPP_INFO(this->get_logger(), "Starting initial rotation...");
        this->rotate();
        this->publishStatus();
        return;
      } else {
        this->initRotate_ = true;
        RCLCPP_INFO(this->get_logger(), "Initial rotation skipped.");
      }
    }

    if (!this->isMapped() || this->mapEngine_->getFrontierCellsCount() > 0) {
      this->doMap();
    }
  } else {
    RCLCPP_DEBUG_THROTTLE(this->get_logger(), *this->get_clock(), 5000, "Wandering is Paused.");
  }

  this->publishStatus();
}

void WanderingMapper::resetMapHistory()
{
  RCLCPP_INFO(this->get_logger(), "Will Reset visited places...");
  this->mapEngine_->resetVisitedMap();
  this->goalCatcher_->resetVisitedPlaces();
}

bool WanderingMapper::init()
{
  if (!this->initMap()) {
    return false;
  }

  if (!this->areTfFramesPresent()) {
    return false;
  }

  if (!this->getRobotPosition(this->initial_pose_)) {
    return false;
  }

  if (!this->mapEngine_->hasExplorationBounds() && this->exploreBoundHalfExtent_ > 0.0) {
    const double cx = this->initial_pose_.pose.position.x;
    const double cy = this->initial_pose_.pose.position.y;
    const double h = this->exploreBoundHalfExtent_;
    this->mapEngine_->setExplorationBounds(cx - h, cx + h, cy - h, cy + h);
  }

  if (!this->mapEngine_->setRobotPose(this->initial_pose_)) {
    return false;
  }

  return this->goalCatcher_->init();
}

bool WanderingMapper::areTfFramesPresent()
{
  std::vector<std::string> ids;
  this->tf_->_getFrameStrings(ids);
  if (std::find(ids.begin(), ids.end(), this->global_frame_) != ids.end()) {
    if (!(std::find(ids.begin(), ids.end(), this->robot_base_frame_) != ids.end())) {
      RCLCPP_WARN(
        this->get_logger(), "Frame %s not present in tf list...", this->robot_base_frame_.c_str());
      return false;
    }
  } else {
    RCLCPP_WARN(
      this->get_logger(), "Frame %s not present in tf list...", this->global_frame_.c_str());
    return false;
  }

  return true;
}

void WanderingMapper::goToLocation(const geometry_msgs::msg::PoseStamped::SharedPtr msg)
{
  nav2_msgs::action::NavigateToPose::Goal::SharedPtr goal =
    std::make_shared<nav2_msgs::action::NavigateToPose::Goal>();
  goal->pose = *msg;

  this->goalCatcher_->cancel_goal();
  this->activeGoalX_ = goal->pose.pose.position.x;
  this->activeGoalY_ = goal->pose.pose.position.y;
  this->manualGoalActive_ = true;
  this->returningHome_ = false;
  this->goalCatcher_->send_goal(goal, this->now(), false);
}

void WanderingMapper::pauseWanderingCallback(const std_msgs::msg::Bool::ConstPtr msg)
{
  RCLCPP_INFO(this->get_logger(), "pauseWanderingCallback %d", msg->data);
  bool shouldPause = msg->data;
  this->shouldPauseWandering_ = shouldPause;

  if (shouldPause) {
    if (this->goalCatcher_->isMoving() && !this->manualGoalActive_ && !this->returningHome_) {
      this->mapEngine_->unmarkVisitedWorldCoord(this->activeGoalX_, this->activeGoalY_);
    }
    this->goalCatcher_->cancel_goal();
    this->returningHome_ = false;
    this->manualGoalActive_ = false;
    if (this->resetHistoryOnPause_) {
      this->resetMapHistory();
    }
  }
}

void WanderingMapper::setBoundsCallback(const std_msgs::msg::Float64MultiArray::SharedPtr msg)
{
  if (msg->data.empty()) {
    this->mapEngine_->clearExplorationBounds();
    RCLCPP_INFO(this->get_logger(), "Cleared exploration bounds.");
    return;
  }
  if (msg->data.size() == 4) {
    this->mapEngine_->setExplorationBounds(msg->data[0], msg->data[1], msg->data[2], msg->data[3]);
    RCLCPP_INFO(
      this->get_logger(), "Updated exploration bounds: [%.2f, %.2f] x [%.2f, %.2f]", msg->data[0],
      msg->data[1], msg->data[2], msg->data[3]);
  }
}

bool WanderingMapper::returnToHome()
{
  if (!this->initialized_) {
    return false;
  }
  this->shouldPauseWandering_ = true;
  this->goalCatcher_->cancel_goal();
  auto goal = std::make_shared<nav2_msgs::action::NavigateToPose::Goal>();
  goal->pose = this->initial_pose_;
  geometry_msgs::msg::PoseStamped currentPose;
  if (
    this->tf_->canTransform(
      this->global_frame_, this->robot_base_frame_, tf2::TimePointZero,
      tf2::durationFromSec(0.0)) &&
    this->getRobotPosition(currentPose)) {
    const double dx = this->initial_pose_.pose.position.x - currentPose.pose.position.x;
    const double dy = this->initial_pose_.pose.position.y - currentPose.pose.position.y;
    if (std::hypot(dx, dy) > 0.15) {
      const double yaw = std::atan2(dy, dx);
      goal->pose.pose.orientation.x = 0.0;
      goal->pose.pose.orientation.y = 0.0;
      goal->pose.pose.orientation.z = std::sin(yaw * 0.5);
      goal->pose.pose.orientation.w = std::cos(yaw * 0.5);
    }
  }
  this->activeGoalX_ = goal->pose.pose.position.x;
  this->activeGoalY_ = goal->pose.pose.position.y;
  this->returningHome_ = true;
  this->manualGoalActive_ = false;
  this->goalCatcher_->send_goal(goal, this->now(), false);
  return this->goalCatcher_->isMoving();
}

void WanderingMapper::handleReturnHome(
  const std::shared_ptr<std_srvs::srv::Trigger::Request> /*request*/,
  std::shared_ptr<std_srvs::srv::Trigger::Response> response)
{
  if (!this->initialized_) {
    response->success = false;
    response->message = "Wandering mapper is not initialized yet";
    return;
  }
  response->success = this->returnToHome();
  response->message = response->success ? "Returning to home pose via Nav2"
                                        : "Failed to dispatch return-to-home goal";
}

void WanderingMapper::handleResetHistory(
  const std::shared_ptr<std_srvs::srv::Trigger::Request> /*request*/,
  std::shared_ptr<std_srvs::srv::Trigger::Response> response)
{
  this->resetMapHistory();
  response->success = true;
  response->message = "Visited map and goal history reset";
}

void WanderingMapper::publishStatus()
{
  if (!this->statusPublisher_) {
    return;
  }
  diagnostic_msgs::msg::DiagnosticStatus status;
  status.name = "wandering_mapper";
  status.hardware_id = this->robot_base_frame_;

  std::string state = "initializing";
  status.level = diagnostic_msgs::msg::DiagnosticStatus::WARN;
  if (this->initialized_) {
    if (this->returningHome_ && this->goalCatcher_->isMoving()) {
      state = "returning_home";
      status.level = diagnostic_msgs::msg::DiagnosticStatus::OK;
    } else if (this->manualGoalActive_ && this->goalCatcher_->isMoving()) {
      state = "manual_goal";
      status.level = diagnostic_msgs::msg::DiagnosticStatus::OK;
    } else if (this->shouldPauseWandering_) {
      state = "paused";
      status.level = diagnostic_msgs::msg::DiagnosticStatus::WARN;
    } else if (
      this->mapEngine_->getUnexploredPrstg() < this->unexploredGoalPct_ &&
      this->mapEngine_->getFrontierCellsCount() == 0) {
      state = "mapped";
      status.level = diagnostic_msgs::msg::DiagnosticStatus::OK;
    } else {
      state = "exploring";
      status.level = diagnostic_msgs::msg::DiagnosticStatus::OK;
    }
  }
  status.message = state;

  auto add_kv = [&status](const std::string & key, const std::string & value) {
    diagnostic_msgs::msg::KeyValue kv;
    kv.key = key;
    kv.value = value;
    status.values.push_back(kv);
  };

  add_kv("state", state);
  add_kv("paused", this->shouldPauseWandering_ ? "true" : "false");
  add_kv("moving", this->goalCatcher_->isMoving() ? "true" : "false");
  add_kv("free_pct", std::to_string(this->mapEngine_->getFreePrctg()));
  add_kv("occupied_pct", std::to_string(this->mapEngine_->getOccupiedPrctg()));
  add_kv("unexplored_pct", std::to_string(this->mapEngine_->getUnexploredPrstg()));
  add_kv("unexplored_goal_pct", std::to_string(this->unexploredGoalPct_));
  add_kv("map_width", std::to_string(this->mapEngine_->getMapWidth()));
  add_kv("map_height", std::to_string(this->mapEngine_->getMapHeight()));
  add_kv("map_resolution", std::to_string(this->mapEngine_->getMapResolution()));
  add_kv("origin_x", std::to_string(this->mapEngine_->getOriginX()));
  add_kv("origin_y", std::to_string(this->mapEngine_->getOriginY()));
  add_kv("total_cells", std::to_string(this->mapEngine_->getTotalCells()));
  add_kv("free_cells", std::to_string(this->mapEngine_->getFreeCells()));
  add_kv("occupied_cells", std::to_string(this->mapEngine_->getOccupiedCells()));
  add_kv("unexplored_cells", std::to_string(this->mapEngine_->getUnexploredCells()));
  add_kv("visited_cells", std::to_string(this->mapEngine_->getVisitedCellsCount()));
  add_kv("frontier_cells", std::to_string(this->mapEngine_->getFrontierCellsCount()));
  add_kv("search_ms", std::to_string(this->mapEngine_->getLastSearchMs()));
  add_kv("search_method", this->mapEngine_->getLastSearchMethod());
  add_kv("sent_goals_count", std::to_string(this->goalCatcher_->getSentGoals().size()));
  add_kv("blocked_goals_count", std::to_string(this->goalCatcher_->getBlockedGoals().size()));
  {
    const auto sent = this->goalCatcher_->getSentGoals();
    std::ostringstream sent_ss;
    sent_ss << std::fixed << std::setprecision(2);
    const std::size_t start_idx = sent.size() > 30 ? sent.size() - 30 : 0;
    for (std::size_t idx = start_idx; idx < sent.size(); ++idx) {
      if (idx > start_idx) {
        sent_ss << ";";
      }
      sent_ss << sent[idx].pose.pose.position.x << "," << sent[idx].pose.pose.position.y;
    }
    add_kv("sent_goals_xy", sent_ss.str());
  }
  {
    const auto blocked = this->goalCatcher_->getBlockedGoals();
    std::ostringstream blk_ss;
    blk_ss << std::fixed << std::setprecision(2);
    const std::size_t start_idx = blocked.size() > 30 ? blocked.size() - 30 : 0;
    for (std::size_t idx = start_idx; idx < blocked.size(); ++idx) {
      if (idx > start_idx) {
        blk_ss << ";";
      }
      blk_ss << blocked[idx].pose.pose.position.x << "," << blocked[idx].pose.pose.position.y;
    }
    add_kv("blocked_goals_xy", blk_ss.str());
  }
  add_kv("active_goal_x", std::to_string(this->activeGoalX_));
  add_kv("active_goal_y", std::to_string(this->activeGoalY_));
  add_kv("distance_remaining", std::to_string(this->goalCatcher_->getDistanceRemaining()));
  add_kv("home_x", std::to_string(this->initial_pose_.pose.position.x));
  add_kv("home_y", std::to_string(this->initial_pose_.pose.position.y));
  if (this->mapEngine_->hasExplorationBounds()) {
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;
    this->mapEngine_->getExplorationBounds(minX, maxX, minY, maxY);
    add_kv("bounded", "true");
    add_kv("bound_min_x", std::to_string(minX));
    add_kv("bound_max_x", std::to_string(maxX));
    add_kv("bound_min_y", std::to_string(minY));
    add_kv("bound_max_y", std::to_string(maxY));
  } else {
    add_kv("bounded", "false");
  }

  diagnostic_msgs::msg::DiagnosticArray report;
  report.header.stamp = this->now();
  report.status.push_back(status);
  this->statusPublisher_->publish(report);
}

bool WanderingMapper::initMap()
{
  RCLCPP_DEBUG_THROTTLE(this->get_logger(), *this->get_clock(), 2000, "Waiting for the map");
  return this->mapEngine_->init();
}

bool WanderingMapper::isMapped()
{
  this->mapEngine_->checkMapCoverage();
  if (
    this->mapEngine_->getUnexploredPrstg() < this->unexploredGoalPct_ &&
    this->mapEngine_->getFrontierCellsCount() == 0) {
    RCLCPP_INFO_THROTTLE(this->get_logger(), *this->get_clock(), 5000, "Mapped!");
    return true;
  } else if (this->shouldStop_) {
    return true;
  }

  if (this->mapEngine_->shouldReset()) {
    RCLCPP_WARN(rclcpp::get_logger("wandering_mapper"), "Resetting visited goals...");
    this->goalCatcher_->resetVisitedPlaces();
    this->initRotate_ = false;
    return true;
  }

  return false;
}

bool WanderingMapper::getRobotPosition(geometry_msgs::msg::PoseStamped & pose)
{
  if (!nav2_util::getCurrentPose(
        pose, *tf_, global_frame_, robot_base_frame_, transform_tolerance_)) {
    RCLCPP_ERROR(this->get_logger(), "Current robot pose is not available.");
    return false;
  }

  return true;
}

void WanderingMapper::doMap()
{
  if (this->goalCatcher_->isMoving()) {
    return;
  }

  if (this->shouldResetAll_ && this->now() < this->retryWaitUntil_) {
    return;
  }

  geometry_msgs::msg::PoseStamped robotPose;
  if (!this->getRobotPosition(robotPose)) {
    return;
  }

  this->mapEngine_->setRobotPose(robotPose);
  double x = 0.0, y = 0.0;
  for (int attempt = 0; attempt < 8; ++attempt) {
    if (!this->mapEngine_->getNextGoalCoord(x, y)) {
      RCLCPP_INFO_THROTTLE(
        this->get_logger(), *this->get_clock(), 5000,
        "No more coordinates for mapping! Area is either mapped or robot is stuck.");
      if (!this->shouldResetAll_) {
        this->retryWaitUntil_ = this->now() + rclcpp::Duration::from_seconds(2.0);
        this->shouldResetAll_ = true;
      } else {
        this->resetMapHistory();
        this->shouldResetAll_ = false;
      }
      return;
    }

    nav2_msgs::action::NavigateToPose::Goal::SharedPtr goal =
      std::make_shared<nav2_msgs::action::NavigateToPose::Goal>();
    goal->pose.pose.position.x = x;
    goal->pose.pose.position.y = y;

    const double yaw = std::atan2(y - robotPose.pose.position.y, x - robotPose.pose.position.x);
    goal->pose.pose.orientation.x = 0.0;
    goal->pose.pose.orientation.y = 0.0;
    goal->pose.pose.orientation.z = std::sin(yaw * 0.5);
    goal->pose.pose.orientation.w = std::cos(yaw * 0.5);

    this->activeGoalX_ = x;
    this->activeGoalY_ = y;
    this->returningHome_ = false;
    this->manualGoalActive_ = false;
    this->goalCatcher_->send_goal(goal, rclcpp::Node::now(), false);
    this->shouldResetAll_ = false;
    if (this->goalCatcher_->isMoving()) {
      return;
    }
  }
}

void WanderingMapper::rotate()
{
  if (this->goalCatcher_->isRotating()) {
    return;
  }

  geometry_msgs::msg::PoseStamped pose;
  if (!this->getRobotPosition(pose)) {
    return;
  }

  nav2_msgs::action::NavigateToPose::Goal::SharedPtr goal =
    std::make_shared<nav2_msgs::action::NavigateToPose::Goal>();

  goal->pose.pose = pose.pose;
  goal->behavior_tree = std::string(
    ament_index_cpp::get_package_share_directory("wandering_app") + "/behavior_trees/spin360.xml");

  this->goalCatcher_->send_goal(goal, rclcpp::Node::now());
  RCLCPP_INFO(this->get_logger(), "Rotate...");

  this->initRotate_ = true;
}
