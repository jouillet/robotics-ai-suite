#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (C) 2026 Intel Corporation

"""RTAB-Map SLAM and localization building block for the Unitree G1 humanoid.

Supports two operating modes on the G1:
  1. Default 3D LiDAR + 2D Scan mode (use_realsense_rgbd:=false):
     Consumes the 360-degree Livox Mid-360 point cloud (/adbscan/points or raw)
     and derived /scan without requiring on-robot RealSense depth changes.
  2. Optional RGB-D + LiDAR mode (use_realsense_rgbd:=true):
     Synchronizes RealSense D435i RGB + aligned depth via rgbd_sync alongside
     the LiDAR scan when depth streaming is enabled on the G1 onboard computer.
"""

import os

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.conditions import IfCondition, UnlessCondition
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node
from launch_ros.parameter_descriptions import ParameterValue


def generate_launch_description():
    """Start RTAB-Map SLAM or localization for the Unitree G1."""
    bringup_dir = get_package_share_directory("wandering_bringup")

    use_sim_time = LaunchConfiguration("use_sim_time")
    localization = LaunchConfiguration("localization")
    use_realsense_rgbd = LaunchConfiguration("use_realsense_rgbd")
    params_file = LaunchConfiguration("params_file")
    database_path = LaunchConfiguration("database_path")
    frame_id = LaunchConfiguration("frame_id")
    odom_frame_id = LaunchConfiguration("odom_frame_id")
    map_frame_id = LaunchConfiguration("map_frame_id")
    scan_topic = LaunchConfiguration("scan_topic")
    scan_cloud_topic = LaunchConfiguration("scan_cloud_topic")
    rgb_image_topic = LaunchConfiguration("rgb_image_topic")
    rgb_camera_info_topic = LaunchConfiguration("rgb_camera_info_topic")
    aligned_depth_topic = LaunchConfiguration("aligned_depth_topic")

    default_params = os.path.join(bringup_dir, "params", "g1_nav_adbscan.param.yaml")

    common_params = [
        params_file,
        {
            "use_sim_time": ParameterValue(use_sim_time, value_type=bool),
            "database_path": database_path,
            "frame_id": frame_id,
            "odom_frame_id": odom_frame_id,
            "map_frame_id": map_frame_id,
            "publish_tf": True,
            "subscribe_depth": False,
            "subscribe_rgb": False,
            "subscribe_rgbd": ParameterValue(use_realsense_rgbd, value_type=bool),
            "subscribe_scan": False,
            "subscribe_scan_cloud": True,
            "qos_scan": 2,
            "qos_image": 2,
            "qos_camera_info": 2,
            "qos_odom": 2,
            "approx_sync": True,
            "map_always_update": True,
            "RGBD/LinearUpdate": "0.05",
            "RGBD/AngularUpdate": "0.05",
            "Reg/Force3DoF": "true",
            "Reg/Strategy": "2",
            "Grid/Sensor": "0",
            "Grid/3D": "false",
            "Grid/RayTracing": "true",
            "Grid/RangeMax": "4.5",
        },
    ]

    remappings = [
        ("scan", scan_topic),
        ("scan_cloud", scan_cloud_topic),
        ("rgbd_image", "/camera/rgbd_image"),
    ]

    log_both = {"both": "log"}

    rgbd_sync = Node(
        condition=IfCondition(use_realsense_rgbd),
        package="rtabmap_sync",
        executable="rgbd_sync",
        name="rgbd_sync",
        output=log_both,
        parameters=[
            {
                "use_sim_time": ParameterValue(use_sim_time, value_type=bool),
                "approx_sync": True,
            }
        ],
        remappings=[
            ("rgb/image", rgb_image_topic),
            ("rgb/camera_info", rgb_camera_info_topic),
            ("depth/image", aligned_depth_topic),
            ("rgbd_image", "/camera/rgbd_image"),
        ],
    )

    rtabmap_slam = Node(
        condition=UnlessCondition(localization),
        package="rtabmap_slam",
        executable="rtabmap",
        name="rtabmap",
        output=log_both,
        parameters=common_params,
        remappings=remappings,
        arguments=["-d", "--ros-args", "--log-level", "warn"],
    )

    rtabmap_localization = Node(
        condition=IfCondition(localization),
        package="rtabmap_slam",
        executable="rtabmap",
        name="rtabmap",
        output=log_both,
        parameters=common_params
        + [{"Mem/IncrementalMemory": "False", "Mem/InitWMWithAllNodes": "True"}],
        remappings=remappings,
        arguments=["--ros-args", "--log-level", "warn"],
    )

    return LaunchDescription(
        [
            DeclareLaunchArgument("use_sim_time", default_value="false"),
            DeclareLaunchArgument("localization", default_value="false"),
            DeclareLaunchArgument(
                "use_realsense_rgbd",
                default_value="true",
                description="Synchronize RGB + registered depth in addition to 3D LiDAR",
            ),
            DeclareLaunchArgument("params_file", default_value=default_params),
            DeclareLaunchArgument("database_path", default_value="~/.ros/rtabmap_g1.db"),
            DeclareLaunchArgument("frame_id", default_value="pelvis"),
            DeclareLaunchArgument("odom_frame_id", default_value="odom"),
            DeclareLaunchArgument("map_frame_id", default_value="map"),
            DeclareLaunchArgument("scan_topic", default_value="/scan"),
            DeclareLaunchArgument("scan_cloud_topic", default_value="/adbscan/points"),
            DeclareLaunchArgument("rgb_image_topic", default_value="/camera/color/image_raw"),
            DeclareLaunchArgument(
                "rgb_camera_info_topic", default_value="/camera/color/camera_info"
            ),
            DeclareLaunchArgument(
                "aligned_depth_topic",
                default_value="/camera/aligned_depth_to_color/image_raw",
            ),
            rgbd_sync,
            rtabmap_slam,
            rtabmap_localization,
        ]
    )
