// Copyright (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing,
// software distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions
// and limitations under the License.

#include "nav2_adbscan_layer/adbscan_layer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <utility>

#include "nav2_costmap_2d/costmap_math.hpp"
#include "pluginlib/class_list_macros.hpp"
#include "tf2/LinearMath/Transform.hpp"
#include "tf2/utils.hpp"
#include "tf2_geometry_msgs/tf2_geometry_msgs.hpp"
#include "tf2_ros/buffer_interface.hpp"

using nav2_costmap_2d::LETHAL_OBSTACLE;
using nav2_costmap_2d::NO_INFORMATION;
using rcl_interfaces::msg::ParameterType;

namespace nav2_adbscan_layer
{

namespace
{
// Upper bound on queued ObstacleArray messages. Only the most recent
// detections matter (the cache re-marks them every cycle), so a backlog
// accumulated while the costmap is not updating (e.g. before activation)
// must not inflate the first updateBounds() cycle.
constexpr size_t kMaxQueueSize = 10;
}  // namespace

void ADBScanLayer::onInitialize()
{
  auto node = node_.lock();
  if (!node) {
    throw std::runtime_error{"ADBScanLayer: failed to lock lifecycle node"};
  }
  logger_ = node->get_logger();
  clock_ = node->get_clock();

  // Layer::declareParameter() is no longer provided by Nav2 on Lyrical.
  const auto declare_layer_parameter =
    [this, &node](const std::string & param_name, const rclcpp::ParameterValue & value) {
      const std::string full_name = name_ + "." + param_name;
      if (!node->has_parameter(full_name)) {
        node->declare_parameter(full_name, value);
      }
    };

  declare_layer_parameter("enabled", rclcpp::ParameterValue(true));
  declare_layer_parameter("obstacle_topic", rclcpp::ParameterValue(std::string("obstacle_array")));
  declare_layer_parameter(
    "default_obstacle_frame", rclcpp::ParameterValue(std::string("base_link")));
  declare_layer_parameter("fallback_fixed_frame", rclcpp::ParameterValue(std::string("odom")));
  declare_layer_parameter("time_to_live", rclcpp::ParameterValue(0.5));
  declare_layer_parameter("footprint_padding", rclcpp::ParameterValue(0.05));
  declare_layer_parameter("min_mark_radius", rclcpp::ParameterValue(0.04));
  declare_layer_parameter("max_obstacle_extent", rclcpp::ParameterValue(2.5));
  declare_layer_parameter("max_detection_distance", rclcpp::ParameterValue(6.0));
  declare_layer_parameter("transform_tolerance", rclcpp::ParameterValue(0.2));
  declare_layer_parameter("combination_method", rclcpp::ParameterValue(1));

  node->get_parameter(name_ + "." + "enabled", enabled_);
  node->get_parameter(name_ + "." + "obstacle_topic", obstacle_topic_);
  node->get_parameter(name_ + "." + "default_obstacle_frame", default_obstacle_frame_);
  node->get_parameter(name_ + "." + "fallback_fixed_frame", fallback_fixed_frame_);
  node->get_parameter(name_ + "." + "time_to_live", time_to_live_);
  node->get_parameter(name_ + "." + "footprint_padding", footprint_padding_);
  node->get_parameter(name_ + "." + "min_mark_radius", min_mark_radius_);
  node->get_parameter(name_ + "." + "max_obstacle_extent", max_obstacle_extent_);
  node->get_parameter(name_ + "." + "max_detection_distance", max_detection_distance_);
  node->get_parameter(name_ + "." + "transform_tolerance", transform_tolerance_);
  node->get_parameter(name_ + "." + "combination_method", combination_method_);

  global_frame_ = layered_costmap_->getGlobalFrameID();
  rolling_window_ = layered_costmap_->isRolling();

  // This layer owns its own grid; initialise to NO_INFORMATION before matching
  // the master costmap size so the allocated cells start cleared.
  default_value_ = NO_INFORMATION;
  ADBScanLayer::matchSize();
  current_ = true;

  rclcpp::QoS qos = rclcpp::SensorDataQoS();
#if __has_include("nav2_ros_common/lifecycle_node.hpp")
  // nav2::LifecycleNode (Lyrical) takes the callback before the QoS.
  sub_ = node->create_subscription<nav2_dynamic_msgs::msg::ObstacleArray>(
    obstacle_topic_, std::bind(&ADBScanLayer::obstacleCallback, this, std::placeholders::_1), qos);
#else
  sub_ = node->create_subscription<nav2_dynamic_msgs::msg::ObstacleArray>(
    obstacle_topic_, qos, std::bind(&ADBScanLayer::obstacleCallback, this, std::placeholders::_1));
#endif
  parameter_callback_handle_ = node->add_on_set_parameters_callback(
    std::bind(&ADBScanLayer::onParametersSet, this, std::placeholders::_1));

  RCLCPP_INFO(
    logger_, "ADBScanLayer '%s' initialized: topic='%s' global_frame='%s' ttl=%.2fs padding=%.2fm",
    name_.c_str(), obstacle_topic_.c_str(), global_frame_.c_str(), time_to_live_,
    footprint_padding_);
}

void ADBScanLayer::obstacleCallback(const nav2_dynamic_msgs::msg::ObstacleArray::SharedPtr msg)
{
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (queue_.size() >= kMaxQueueSize) {
    queue_.erase(queue_.begin());
  }
  queue_.push_back(msg);
}

rcl_interfaces::msg::SetParametersResult ADBScanLayer::onParametersSet(
  const std::vector<rclcpp::Parameter> & parameters)
{
  rcl_interfaces::msg::SetParametersResult result;
  result.successful = false;

  bool enabled = enabled_;
  double time_to_live = time_to_live_;
  double footprint_padding = footprint_padding_;
  double min_mark_radius = min_mark_radius_;
  double max_obstacle_extent = max_obstacle_extent_;
  double max_detection_distance = max_detection_distance_;
  double transform_tolerance = transform_tolerance_;
  int combination_method = combination_method_;

  for (const auto & parameter : parameters) {
    const std::string & name = parameter.get_name();
    if (
      name == name_ + ".obstacle_topic" || name == name_ + ".default_obstacle_frame" ||
      name == name_ + ".fallback_fixed_frame") {
      result.reason = name + " can only be changed while the layer is reinitialized";
      return result;
    }
    if (name == name_ + ".enabled") {
      if (parameter.get_type() != rclcpp::ParameterType::PARAMETER_BOOL) {
        result.reason = name + " must be a boolean";
        return result;
      }
      enabled = parameter.as_bool();
    } else if (name == name_ + ".time_to_live") {
      time_to_live = parameter.as_double();
    } else if (name == name_ + ".footprint_padding") {
      footprint_padding = parameter.as_double();
    } else if (name == name_ + ".min_mark_radius") {
      min_mark_radius = parameter.as_double();
    } else if (name == name_ + ".max_obstacle_extent") {
      max_obstacle_extent = parameter.as_double();
    } else if (name == name_ + ".max_detection_distance") {
      max_detection_distance = parameter.as_double();
    } else if (name == name_ + ".transform_tolerance") {
      transform_tolerance = parameter.as_double();
    } else if (name == name_ + ".combination_method") {
      combination_method = parameter.as_int();
    }
  }

  if (
    time_to_live < 0.0 || footprint_padding < 0.0 || min_mark_radius < 0.0 ||
    max_obstacle_extent <= 0.0 || max_detection_distance < 0.0 || transform_tolerance < 0.0 ||
    (combination_method != 0 && combination_method != 1)) {
    result.reason = "ADBScan layer parameters are outside their valid ranges";
    return result;
  }

  std::lock_guard<std::recursive_mutex> lock(mutex_);
  enabled_ = enabled;
  time_to_live_ = time_to_live;
  footprint_padding_ = footprint_padding;
  min_mark_radius_ = min_mark_radius;
  max_obstacle_extent_ = max_obstacle_extent;
  max_detection_distance_ = max_detection_distance;
  transform_tolerance_ = transform_tolerance;
  combination_method_ = combination_method;
  if (!enabled_) {
    queue_.clear();
    cache_.clear();
  }
  result.successful = true;
  return result;
}

std::string ADBScanLayer::uuidToKey(const std::array<uint8_t, 16> & uuid)
{
  static const char * hex = "0123456789abcdef";
  std::string key;
  key.reserve(32);
  for (uint8_t b : uuid) {
    key.push_back(hex[(b >> 4) & 0xF]);
    key.push_back(hex[b & 0xF]);
  }
  return key;
}

void ADBScanLayer::ingestQueuedMessages(const rclcpp::Time & now)
{
  const rclcpp::Duration ttl = rclcpp::Duration::from_seconds(time_to_live_);

  for (const auto & msg : queue_) {
    // ADBSCAN may not stamp the header; fall back to a configured frame and
    // to the latest available transform when the stamp is empty.
    std::string source_frame =
      msg->header.frame_id.empty() ? default_obstacle_frame_ : msg->header.frame_id;
    rclcpp::Time stamp(msg->header.stamp, now.get_clock_type());

    // Resolve the transform once per message and never wait on TF: this runs
    // on the costmap update thread while holding the layer lock, so a blocking
    // lookup here stalls the whole costmap (and its activation). When the
    // exact stamp is not resolvable yet (e.g. a low-rate map->odom published
    // by the SLAM backend), compose the newest available global->fixed
    // transform (slowly varying SLAM correction) with the exact-stamp
    // fixed->source transform (high-rate odometry) so obstacle placement does
    // not lag robot motion; marking with a fully stale robot pose would leave
    // a phantom obstacle trail behind a moving robot.
    const bool needs_transform = (source_frame != global_frame_);
    geometry_msgs::msg::TransformStamped transform;
    if (needs_transform) {
      bool have_transform = false;
      try {
        transform = tf_->lookupTransform(
          global_frame_, source_frame, tf2_ros::fromRclcpp(stamp), tf2::durationFromSec(0.0));
        have_transform = true;
      } catch (const tf2::ExtrapolationException &) {
        // Fall through to the composed fallback below.
      } catch (const tf2::TransformException & ex) {
        RCLCPP_DEBUG(
          logger_, "ADBScanLayer: dropping obstacle message, TF %s->%s failed: %s",
          source_frame.c_str(), global_frame_.c_str(), ex.what());
        continue;
      }

      if (!have_transform) {
        try {
          const geometry_msgs::msg::TransformStamped global_from_fixed =
            tf_->lookupTransform(global_frame_, fallback_fixed_frame_, tf2::TimePointZero);

          // Reject a fallback transform that lags the detection by more than
          // the configured tolerance (e.g. the TF source stopped publishing).
          const rclcpp::Time tf_stamp(global_from_fixed.header.stamp, now.get_clock_type());
          if ((stamp - tf_stamp) > rclcpp::Duration::from_seconds(transform_tolerance_)) {
            RCLCPP_DEBUG(
              logger_,
              "ADBScanLayer: dropping obstacle message, latest TF %s->%s is %.2fs older than "
              "the detection (tolerance %.2fs)",
              fallback_fixed_frame_.c_str(), global_frame_.c_str(), (stamp - tf_stamp).seconds(),
              transform_tolerance_);
            continue;
          }

          geometry_msgs::msg::TransformStamped fixed_from_source;
          try {
            fixed_from_source = tf_->lookupTransform(
              fallback_fixed_frame_, source_frame, tf2_ros::fromRclcpp(stamp),
              tf2::durationFromSec(0.0));
          } catch (const tf2::ExtrapolationException &) {
            // The stamp can be marginally newer than the latest odometry
            // sample; the newest transform is accurate enough at that rate.
            fixed_from_source =
              tf_->lookupTransform(fallback_fixed_frame_, source_frame, tf2::TimePointZero);
          }

          tf2::Transform t_global_fixed;
          tf2::Transform t_fixed_source;
          tf2::fromMsg(global_from_fixed.transform, t_global_fixed);
          tf2::fromMsg(fixed_from_source.transform, t_fixed_source);
          transform.header.frame_id = global_frame_;
          transform.header.stamp = stamp;
          transform.child_frame_id = source_frame;
          transform.transform = tf2::toMsg(t_global_fixed * t_fixed_source);
        } catch (const tf2::TransformException & ex) {
          RCLCPP_DEBUG(
            logger_, "ADBScanLayer: dropping obstacle message, TF %s->%s via %s failed: %s",
            source_frame.c_str(), global_frame_.c_str(), fallback_fixed_frame_.c_str(), ex.what());
          continue;
        }
      }
    }

    for (const auto & ob : msg->obstacles) {
      geometry_msgs::msg::PointStamped in;
      in.header.frame_id = source_frame;
      in.header.stamp = stamp;
      in.point = ob.position;

      geometry_msgs::msg::PointStamped out;
      if (!needs_transform) {
        out = in;
      } else {
        tf2::doTransform(in, out, transform);
      }

      // ADBSCAN is intended to report object-sized clusters. Reject a merged
      // ground, wall, or background cluster before it can mask the costmap.
      const double extent = std::max(ob.size.x, ob.size.y);
      if (extent > max_obstacle_extent_) {
        RCLCPP_DEBUG(
          logger_, "ADBScanLayer: dropping %.2fm-wide obstacle (limit %.2fm)", extent,
          max_obstacle_extent_);
        continue;
      }

      // Footprint radius from the obstacle's horizontal extent, plus padding.
      const double half_extent = 0.5 * extent;
      const double radius = std::max(half_extent + footprint_padding_, min_mark_radius_);

      TrackedObstacle tracked;
      tracked.wx = out.point.x;
      tracked.wy = out.point.y;
      tracked.radius = radius;
      tracked.expiry = now + ttl;

      // Spatial deduplication: if an existing cached obstacle is within 0.12 m,
      // refresh it in place instead of accumulating duplicate random UUIDs at 10 Hz.
      std::string target_key = uuidToKey(ob.uuid.uuid);
      for (const auto & existing : cache_) {
        if (std::hypot(existing.second.wx - tracked.wx, existing.second.wy - tracked.wy) < 0.12) {
          target_key = existing.first;
          tracked.radius = std::max(tracked.radius, existing.second.radius);
          break;
        }
      }
      cache_[target_key] = tracked;
    }
  }
  queue_.clear();
}

void ADBScanLayer::purgeExpired(const rclcpp::Time & now)
{
  for (auto it = cache_.begin(); it != cache_.end();) {
    if (it->second.expiry <= now) {
      it = cache_.erase(it);
    } else {
      ++it;
    }
  }
}

void ADBScanLayer::markCircle(double wx, double wy, double radius)
{
  const double x0 = wx - radius;
  const double y0 = wy - radius;
  const double x1 = wx + radius;
  const double y1 = wy + radius;

  int mx0{0}, my0{0}, mx1{0}, my1{0};
  worldToMapEnforceBounds(x0, y0, mx0, my0);
  worldToMapEnforceBounds(x1, y1, mx1, my1);

  const double r2 = radius * radius;
  for (int my = my0; my <= my1; ++my) {
    for (int mx = mx0; mx <= mx1; ++mx) {
      double cx{0.0}, cy{0.0};
      mapToWorld(static_cast<unsigned int>(mx), static_cast<unsigned int>(my), cx, cy);
      const double dx = cx - wx;
      const double dy = cy - wy;
      if (dx * dx + dy * dy <= r2) {
        setCost(static_cast<unsigned int>(mx), static_cast<unsigned int>(my), LETHAL_OBSTACLE);
      }
    }
  }
}

void ADBScanLayer::updateBounds(
  double robot_x, double robot_y, double /*robot_yaw*/, double * min_x, double * min_y,
  double * max_x, double * max_y)
{
  if (!enabled_) {
    return;
  }

  std::lock_guard<std::recursive_mutex> lock(mutex_);

  if (rolling_window_) {
    updateOrigin(robot_x - getSizeInMetersX() / 2.0, robot_y - getSizeInMetersY() / 2.0);
  }

  const rclcpp::Time now = clock_->now();
  ingestQueuedMessages(now);
  purgeExpired(now);

  // Clear the layer's grid and re-stamp all currently valid detections.
  resetMaps();
  current_ = true;

  double m_min_x = std::numeric_limits<double>::max();
  double m_min_y = std::numeric_limits<double>::max();
  double m_max_x = std::numeric_limits<double>::lowest();
  double m_max_y = std::numeric_limits<double>::lowest();
  bool any = false;

  for (const auto & kv : cache_) {
    const TrackedObstacle & ob = kv.second;

    const double d = std::hypot(ob.wx - robot_x, ob.wy - robot_y);
    if (d > max_detection_distance_) {
      continue;
    }

    markCircle(ob.wx, ob.wy, ob.radius);
    any = true;
    m_min_x = std::min(m_min_x, ob.wx - ob.radius);
    m_min_y = std::min(m_min_y, ob.wy - ob.radius);
    m_max_x = std::max(m_max_x, ob.wx + ob.radius);
    m_max_y = std::max(m_max_y, ob.wy + ob.radius);
  }

  // Always include the previous marked region so that cells cleared this cycle
  // are recomputed and republished to the master costmap.
  if (have_last_bounds_) {
    *min_x = std::min(*min_x, last_min_x_);
    *min_y = std::min(*min_y, last_min_y_);
    *max_x = std::max(*max_x, last_max_x_);
    *max_y = std::max(*max_y, last_max_y_);
  }

  if (any) {
    *min_x = std::min(*min_x, m_min_x);
    *min_y = std::min(*min_y, m_min_y);
    *max_x = std::max(*max_x, m_max_x);
    *max_y = std::max(*max_y, m_max_y);

    last_min_x_ = m_min_x;
    last_min_y_ = m_min_y;
    last_max_x_ = m_max_x;
    last_max_y_ = m_max_y;
    have_last_bounds_ = true;
  } else {
    have_last_bounds_ = false;
  }
}

void ADBScanLayer::updateCosts(
  nav2_costmap_2d::Costmap2D & master_grid, int min_i, int min_j, int max_i, int max_j)
{
  if (!enabled_) {
    return;
  }

  std::lock_guard<std::recursive_mutex> lock(mutex_);

  switch (combination_method_) {
    case 0:
      updateWithOverwrite(master_grid, min_i, min_j, max_i, max_j);
      break;
    case 1:
    default:
      updateWithMax(master_grid, min_i, min_j, max_i, max_j);
      break;
  }
}

void ADBScanLayer::onFootprintChanged()
{
  // Footprint padding is applied per-obstacle; nothing to precompute here.
}

void ADBScanLayer::reset()
{
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  queue_.clear();
  cache_.clear();
  have_last_bounds_ = false;
  resetMaps();
  current_ = false;
}

}  // namespace nav2_adbscan_layer

PLUGINLIB_EXPORT_CLASS(nav2_adbscan_layer::ADBScanLayer, nav2_costmap_2d::Layer)
