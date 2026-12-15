# SPDX-License-Identifier: Apache-2.0
# Copyright (C) 2025 Intel Corporation
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing,
# software distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions
# and limitations under the License.

cmake_minimum_required(VERSION 3.8)
project(pointcloud_groundfloor_segmentation VERSION 1.0.0)
cmake_policy(SET CMP0074 NEW)

set(CMAKE_CXX_STANDARD 17)

if((CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang") AND NOT FUZZTEST_FUZZING_MODE)
  add_compile_options(-Wall -Wextra -Wpedantic -Werror -fstack-protector-all -Wno-deprecated-declarations)
endif()

# find dependencies
find_package(ament_cmake REQUIRED)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/RosDebianPackage.cmake)
find_package(rclcpp REQUIRED)
find_package(pcl_conversions REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(depth_image_proc REQUIRED)
find_package(tf2_ros REQUIRED)
find_package(tf2_eigen REQUIRED)
find_package(PCL REQUIRED COMPONENTS common)
find_package(Eigen3 REQUIRED)

# TBB is needed when PCL oneapi components are linked (e.g., libpcl_oneapi_surface_omp.so)
# Only needed for fuzzing on jazzy with clang++-15
if(FUZZTEST_FUZZING_MODE AND DEFINED ENV{ROS_DISTRO} AND "$ENV{ROS_DISTRO}" STREQUAL "jazzy")
  find_package(TBB)
  if(TBB_FOUND)
    message(STATUS "TBB found: ${TBB_VERSION}")
  else()
    message(STATUS "TBB not found via find_package, will try -ltbb")
  endif()
endif()

include_directories(include SYSTEM
  ${PCL_INCLUDE_DIRS}
  ${tf2_ros_INCLUDE_DIRS}
  ${tf2_eigen_INCLUDE_DIRS}
)

### RealSense ground floor segmentation node

add_executable(${PROJECT_NAME}
  src/groundfloor_segmentation_node.cpp
  src/Monitor.cpp
)

target_include_directories(${PROJECT_NAME} PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE
  ${depth_image_proc_INCLUDE_DIRS}
)
target_compile_features(${PROJECT_NAME} PUBLIC c_std_99 cxx_std_17)  # Require C99 and C++17

# Link TBB first to ensure symbols available for libpcl_oneapi_surface_omp.so
# Only needed for fuzzing on jazzy with clang++-15
if(FUZZTEST_FUZZING_MODE AND DEFINED ENV{ROS_DISTRO} AND "$ENV{ROS_DISTRO}" STREQUAL "jazzy")
  target_link_libraries(${PROJECT_NAME} PRIVATE
    /opt/intel/oneapi/redist/lib/libtbb.so.12
  )
endif()

target_link_libraries(${PROJECT_NAME} PRIVATE
  rclcpp::rclcpp
  ${sensor_msgs_TARGETS}
  tf2_ros::tf2_ros
  tf2_eigen::tf2_eigen
  image_geometry::image_geometry
  pcl_common
)

if(TARGET pcl_conversions::pcl_conversions)
  target_link_libraries(${PROJECT_NAME} PRIVATE pcl_conversions::pcl_conversions)
else()
  # Humble and Jazzy pcl_conversions do not export a CMake target
  target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE ${pcl_conversions_INCLUDE_DIRS})
  target_link_libraries(${PROJECT_NAME} PRIVATE ${pcl_msgs_TARGETS})
endif()

### Pointcloud input node

add_executable(pointcloud_input_node
  src/pointcloud_input_node.cpp
)

target_include_directories(pointcloud_input_node PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
target_compile_features(pointcloud_input_node PUBLIC c_std_99 cxx_std_17)  # Require C99 and C++17

# Link TBB first to ensure symbols available for libpcl_oneapi_surface_omp.so
# Only needed for fuzzing on jazzy with clang++-15
if(FUZZTEST_FUZZING_MODE AND DEFINED ENV{ROS_DISTRO} AND "$ENV{ROS_DISTRO}" STREQUAL "jazzy")
  target_link_libraries(pointcloud_input_node PRIVATE
    /opt/intel/oneapi/redist/lib/libtbb.so.12
  )
endif()

target_link_libraries(pointcloud_input_node PRIVATE
  rclcpp::rclcpp
  ${sensor_msgs_TARGETS}
  tf2_ros::tf2_ros
  pcl_common
)

ament_package()

# ####################################################################
# install
# ####################################################################

install(TARGETS pointcloud_input_node
  DESTINATION lib/${PROJECT_NAME})

install(TARGETS ${PROJECT_NAME}
  DESTINATION lib/${PROJECT_NAME})

install(
  DIRECTORY launch params rviz
  DESTINATION share/${PROJECT_NAME}
)

install(
  PROGRAMS scripts/twist_bridge.py
  DESTINATION lib/${PROJECT_NAME}
)

####################################################################
# tests
####################################################################
IF(BUILD_TEST)
  include(${CMAKE_SOURCE_DIR}/cmake/gtest.cmake)
  add_subdirectory(test)
ENDIF(BUILD_TEST)

####################################################################
# Debian packaging (CPACK)
####################################################################
configure_ros_debian_package_with_metadata(
  PACKAGE_NAME "ros-${ROS_DISTRO}-pointcloud-groundfloor-segmentation"
  DESCRIPTION "Pointcloud groundfloor segmentation, a ROS package for real-time groundfloor extraction from 3D pointcloud."
  CONTACT "ECI Maintainer <eci.maintainer@intel.com>"
  BUILD_DEPENDS
    "build-essential"
    "ninja-build"
    "cmake"
    "libpcl-dev"
    "libeigen3-dev"
    "libopencv-dev"
    "libgtest-dev"
    "ros-${ROS_DISTRO}-ament-cmake"
    "ros-${ROS_DISTRO}-ament-lint-auto"
    "ros-${ROS_DISTRO}-ament-lint-common"
    "ros-${ROS_DISTRO}-rclcpp"
    "ros-${ROS_DISTRO}-sensor-msgs"
    "ros-${ROS_DISTRO}-pcl-conversions"
    "ros-${ROS_DISTRO}-depth-image-proc"
    "ros-${ROS_DISTRO}-tf2-ros"
    "ros-${ROS_DISTRO}-tf2-eigen"
    "ros-${ROS_DISTRO}-tf2-geometry-msgs"
    "ros-${ROS_DISTRO}-nav2-bringup"
  DEPENDS
    # The oneAPI PCL debs ship no shlibs, so CPack's SHLIBDEPS cannot add this itself
    "libpcl-common${PCL_VERSION_MAJOR}.${PCL_VERSION_MINOR}"
    "ros-${ROS_DISTRO}-rclcpp"
    "ros-${ROS_DISTRO}-sensor-msgs"
    "ros-${ROS_DISTRO}-pcl-conversions"
    "ros-${ROS_DISTRO}-depth-image-proc"
    "ros-${ROS_DISTRO}-tf2-ros"
    "ros-${ROS_DISTRO}-tf2-eigen"
    "ros-${ROS_DISTRO}-tf2-geometry-msgs"
    "ros-${ROS_DISTRO}-nav2-bringup"
)
