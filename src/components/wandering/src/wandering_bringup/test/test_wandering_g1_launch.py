# Copyright (C) 2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0

"""Contract tests for the Unitree G1 wandering launch and parameter files."""

import importlib.util
from pathlib import Path

from launch.actions import DeclareLaunchArgument
from launch_ros.actions import Node
import yaml


BRINGUP_DIR = Path(__file__).parents[1]
LAUNCH_DIR = BRINGUP_DIR / "launch"
PARAMS_DIR = BRINGUP_DIR / "params"


def load_launch_module(filename):
    """Load a launch module from wandering_bringup/launch."""
    launch_file = LAUNCH_DIR / filename
    spec = importlib.util.spec_from_file_location(launch_file.stem, launch_file)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.get_package_share_directory = lambda package: f"/share/{package}"
    return module


def test_g1_launch_exposes_dual_slam_and_dashboard_arguments():
    """Verify wandering_g1.launch.py declares SLAM, sensor, gate, and dashboard args."""
    module = load_launch_module("wandering_g1.launch.py")
    description = module.generate_launch_description()

    arguments = {
        action.name: action
        for action in description.entities
        if isinstance(action, DeclareLaunchArgument)
    }
    assert {
        "slam_backend",
        "localization",
        "use_realsense_rgbd",
        "enable_adbscan",
        "start_sensor_frames",
        "start_compute_gate",
        "start_dashboard",
        "start_wandering",
        "start_receiver",
        "receiver_backend",
        "robot_host",
        "robot_workspace",
        "max_linear_velocity",
        "min_linear_velocity",
        "dashboard_port",
        "pointcloud_topic",
        "scan_topic",
        "odometry_topic",
        "robot_base_frame",
        "raw_lidar_pitch_deg",
        "viewer_lidar_pitch_deg",
        "explore_bound_half_extent_m",
        "video_interface",
    } <= set(arguments)

    assert arguments["raw_lidar_pitch_deg"].default_value[0].text == "-14.12"
    assert arguments["viewer_lidar_pitch_deg"].default_value[0].text == "-14.12"

    assert arguments["slam_backend"].choices == ["slam_toolbox", "rtabmap"]
    assert arguments["receiver_backend"].choices == ["unitree", "fake"]

    nodes = [action for action in description.entities if isinstance(action, Node)]
    executables = {node.node_executable for node in nodes}
    assert {
        "compute_gate",
        "wandering",
        "operator_dashboard",
    } <= executables


def test_dep_rtabmap_g1_launch_supports_lidar_and_optional_rgbd():
    """Verify dep_rtabmap_g1.launch.py configures 3D scan_cloud and optional rgbd_sync."""
    module = load_launch_module("dep_rtabmap_g1.launch.py")
    description = module.generate_launch_description()

    arguments = {
        action.name for action in description.entities if isinstance(action, DeclareLaunchArgument)
    }
    assert {
        "use_realsense_rgbd",
        "localization",
        "scan_topic",
        "scan_cloud_topic",
        "rgb_image_topic",
        "aligned_depth_topic",
    } <= arguments

    nodes = [action for action in description.entities if isinstance(action, Node)]
    executables = [node.node_executable for node in nodes]
    assert "rgbd_sync" in executables
    assert executables.count("rtabmap") == 2


def test_g1_nav_and_perception_params_respect_humanoid_envelope():
    """Verify G1 YAML configs enforce unstamped Twist, reverse bounds, and pelvis frame."""
    nav_params = yaml.safe_load((PARAMS_DIR / "g1_nav_adbscan.param.yaml").read_text())
    fusion_params = yaml.safe_load((PARAMS_DIR / "pointcloud_fusion_g1.yaml").read_text())
    adbscan_params = yaml.safe_load((PARAMS_DIR / "adbscan_g1.yaml").read_text())

    ctrl = nav_params["controller_server"]["ros__parameters"]
    assert ctrl["enable_stamped_cmd_vel"] is False
    goal_checker = ctrl["general_goal_checker"]
    assert goal_checker["stateful"] is True
    dwb = ctrl["FollowPath"]
    assert -0.5 <= dwb["min_vel_x"] <= 0.0
    assert 0.0 < dwb["max_vel_x"] <= 0.5
    assert 0.0 < dwb["max_vel_theta"] <= 0.6

    smoother = nav_params["velocity_smoother"]["ros__parameters"]
    assert smoother["enable_stamped_cmd_vel"] is False
    assert smoother["min_velocity"][0] >= -0.5
    assert smoother["max_velocity"][0] <= 0.5
    assert smoother["max_velocity"][2] <= 0.6

    local_cm = nav_params["local_costmap"]["local_costmap"]["ros__parameters"]
    global_cm = nav_params["global_costmap"]["global_costmap"]["ros__parameters"]
    assert "adbscan_layer" in local_cm["plugins"]
    assert "adbscan_layer" in global_cm["plugins"]
    assert local_cm["robot_base_frame"] == "pelvis"
    assert global_cm["robot_base_frame"] == "pelvis"

    fusion = fusion_params["adbscan_pointcloud_fusion"]["ros__parameters"]
    assert fusion["target_frame"] == "pelvis"
    assert fusion["fuse_cloud"] is True
    assert fusion["fuse_scan"] is False

    adb = adbscan_params["adbscan_sub_node"]["ros__parameters"]
    assert adb["Lidar_type"] == "3D"
