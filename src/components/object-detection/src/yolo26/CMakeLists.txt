# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.8)
project(yolo26)

find_package(ament_cmake REQUIRED)

ament_package()

include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/RosDebianPackage.cmake)
configure_ros_debian_package_with_metadata(
  PACKAGE_NAME "ros-${ROS_DISTRO}-openvino-yolo26"
  DESCRIPTION "Metapackage for the YOLO26 pipelines of the ROS 2 OpenVINO toolkit"
  CONTACT "ECI Maintainer <eci.maintainer@intel.com>"
  BUILD_DEPENDS
    "cmake"
    "ros-${ROS_DISTRO}-ament-cmake"
  DEPENDS
    "ros-${ROS_DISTRO}-openvino-node (>= 2026.5.0)"
    "ros-${ROS_DISTRO}-object-msgs (>= 0.5.0)"
)
