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
#ifndef WANDERING_APP__WANDERINGMAPPER_H_
#define WANDERING_APP__WANDERINGMAPPER_H_

#include <tf2_ros/buffer.hpp>
#include <tf2_ros/transform_listener.hpp>

#include <functional>
#include <future>
#include <memory>
#include <string>

#include "GoalCatcher.h"
#include "MapEngine.h"
#include "ament_index_cpp/get_package_share_directory.hpp"
#include "diagnostic_msgs/msg/diagnostic_array.hpp"
#include "geometry_msgs/msg/twist.hpp"
#include "nav_msgs/msg/occupancy_grid.hpp"
#include "rclcpp/rclcpp.hpp"
#include <nav2_msgs/action/navigate_to_pose.hpp>
#include <std_msgs/msg/bool.hpp>
#include <std_msgs/msg/float64_multi_array.hpp>
#include <std_srvs/srv/trigger.hpp>

class WanderingMapper : public rclcpp::Node
{
public:
  WanderingMapper();
  ~WanderingMapper();
  bool init();
  bool isMapped();
  void doMap();
  bool returnToHome();

protected:
  bool areTfFramesPresent();
  bool initialized_;
  std::shared_ptr<MapEngine> mapEngine_;
  std::shared_ptr<GoalCatcher> goalCatcher_;

private:
  bool getRobotPosition(geometry_msgs::msg::PoseStamped & pose);
  void goToLocation(const geometry_msgs::msg::PoseStamped::SharedPtr msg);
  void pauseWanderingCallback(const std_msgs::msg::Bool::ConstPtr msg);
  void setBoundsCallback(const std_msgs::msg::Float64MultiArray::SharedPtr msg);
  void handleReturnHome(
    const std::shared_ptr<std_srvs::srv::Trigger::Request> request,
    std::shared_ptr<std_srvs::srv::Trigger::Response> response);
  void handleResetHistory(
    const std::shared_ptr<std_srvs::srv::Trigger::Request> request,
    std::shared_ptr<std_srvs::srv::Trigger::Response> response);
  void publishStatus();
  void resetMapHistory();
  bool initMap();
  void timerCallback();
  void rotate();

  rclcpp::Subscription<nav_msgs::msg::OccupancyGrid>::SharedPtr mapSubscription_;
  rclcpp::Subscription<nav_msgs::msg::OccupancyGrid>::SharedPtr costMapSubscription_;
  rclcpp::Subscription<geometry_msgs::msg::PoseStamped>::SharedPtr poseSubscription_;
  rclcpp::Subscription<std_msgs::msg::Bool>::SharedPtr pauseWanderingSubscription;
  rclcpp::Subscription<std_msgs::msg::Float64MultiArray>::SharedPtr boundsSubscription_;
  rclcpp::Service<std_srvs::srv::Trigger>::SharedPtr returnHomeService_;
  rclcpp::Service<std_srvs::srv::Trigger>::SharedPtr resetHistoryService_;
  rclcpp::Publisher<diagnostic_msgs::msg::DiagnosticArray>::SharedPtr statusPublisher_;

  std::shared_ptr<tf2_ros::Buffer> tf_;
  std::shared_ptr<tf2_ros::TransformListener> listener_;
  rclcpp::TimerBase::SharedPtr timer_;
  geometry_msgs::msg::PoseStamped initial_pose_;
  double transform_tolerance_, robotRadius_;
  double unexploredGoalPct_;
  double exploreBoundHalfExtent_;
  double activeGoalX_, activeGoalY_;
  std::string global_frame_;
  std::string robot_base_frame_;
  std::string occupancyGridTopic_;
  std::string costMapTopic_;
  bool useCostmap_;
  bool shouldStop_, initRotate_, shouldResetAll_, shouldPauseWandering_;
  bool enableInitialRotation_;
  bool resetHistoryOnPause_;
  bool returningHome_;
  bool manualGoalActive_;
  rclcpp::Time retryWaitUntil_;
};

#endif  // WANDERING_APP__WANDERINGMAPPER_H_
