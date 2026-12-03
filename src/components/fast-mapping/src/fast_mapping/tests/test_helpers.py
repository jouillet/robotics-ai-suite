#! /usr/bin/python3
# Copyright (C) 2025-2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0

"""Common helper functions and ROS 2 test harness for FastMapping E2E tests."""

import array
import os
import signal
import subprocess
import time

import rclpy
from rclpy.node import Node
from rclpy.qos import DurabilityPolicy, HistoryPolicy, QoSProfile, ReliabilityPolicy
from geometry_msgs.msg import TransformStamped
from nav_msgs.msg import OccupancyGrid
from sensor_msgs.msg import CameraInfo, Image
from tf2_msgs.msg import TFMessage
from visualization_msgs.msg import Marker, MarkerArray


DEFAULT_FRAME_ID = "camera_color_optical_frame"
DEFAULT_MAP_FRAME = "map"
DEFAULT_IMAGE_WIDTH = 160
DEFAULT_IMAGE_HEIGHT = 120
DEFAULT_FOCAL_LENGTH = 100.0
# Rotation quaternion mapping optical frame (+Z forward, +X right, +Y down)
# into map frame (+X forward, +Y left, +Z up): (-0.5, 0.5, -0.5, 0.5).
OPTICAL_TO_MAP_QUAT = (-0.5, 0.5, -0.5, 0.5)


def wait_for_process_ready(process, max_wait=15, node_name="/fast_mapping_node"):
    """Wait for process to be ready by checking if it's still running and responsive.

    Args:
        process: subprocess.Popen object to monitor
        max_wait: maximum time to wait in seconds
        node_name: optional ROS2 node name to check via 'ros2 node list'

    Returns:
        bool: True if process is running and ready, False if timed out or process exited early
    """
    start_time = time.time()
    while time.time() - start_time < max_wait:
        if process.poll() is not None:
            return False
        if node_name:
            try:
                result = subprocess.run(
                    ["ros2", "node", "list"],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    timeout=5,
                    check=False,
                    text=True,
                )
                if node_name in result.stdout:
                    time.sleep(0.5)
                    return True
            except (subprocess.TimeoutExpired, FileNotFoundError):
                pass
        time.sleep(0.2)
    return node_name is None


def wait_for_log_message(log_file_path, expected_message, process=None, max_wait=15):
    """Wait for expected message to appear in log file.

    Args:
        log_file_path: path to log file to monitor
        expected_message: substring to look for in the log
        process: optional subprocess.Popen object to check for early exit
        max_wait: maximum time to wait in seconds

    Returns:
        bool: True if message appeared, False if timed out or process exited early
    """
    start_time = time.time()
    while time.time() - start_time < max_wait:
        if process is not None and process.poll() is not None:
            break
        if os.path.exists(log_file_path):
            try:
                with open(log_file_path, "r", encoding="utf-8") as log_f:
                    if expected_message in log_f.read():
                        return True
            except OSError:
                pass
        time.sleep(0.2)
    if os.path.exists(log_file_path):
        try:
            with open(log_file_path, "r", encoding="utf-8") as log_f:
                return expected_message in log_f.read()
        except OSError:
            pass
    return False


def terminate_process_gracefully(process):
    """Terminate the given process group gracefully, then forcefully if needed.

    Args:
        process: subprocess.Popen object to terminate
    """
    if process is None:
        return
    try:
        os.killpg(os.getpgid(process.pid), signal.SIGINT)
    except ProcessLookupError:
        pass
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        try:
            os.killpg(os.getpgid(process.pid), signal.SIGKILL)
        except ProcessLookupError:
            pass
        process.wait()


def check_fast_mapping_availability():
    """Check if fast_mapping_node is available via ros2 run.

    Returns:
        tuple: (bool, str) - (is_available, error_message)
    """
    try:
        result = subprocess.run(
            ["ros2", "pkg", "executables", "fast_mapping"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=10,
            check=False,
            text=True,
        )
        if result.returncode != 0 or "fast_mapping_node" not in result.stdout:
            return False, "fast_mapping_node is not available via ros2."
    except (FileNotFoundError, subprocess.TimeoutExpired):
        return False, "ros2 or fast_mapping_node is not available."

    return True, ""


def start_fast_mapping_node(parameters=None, log_file=None):
    """Start fast_mapping_node as a background process with optional ROS parameters.

    Args:
        parameters: optional dict of parameter names to values
        log_file: optional open file object for stdout/stderr redirection

    Returns:
        subprocess.Popen: The started process
    """
    cmd = ["ros2", "run", "fast_mapping", "fast_mapping_node"]
    if parameters:
        cmd.append("--ros-args")
        for key, value in parameters.items():
            cmd.extend(["-p", f"{key}:={value}"])

    stdout_target = log_file if log_file is not None else subprocess.PIPE
    return subprocess.Popen(  # pylint: disable=consider-using-with
        cmd,
        stdout=stdout_target,
        stderr=subprocess.STDOUT,
        start_new_session=True,
        text=True,
    )


def check_log_for_crashes(log_file_path):
    """Check log file for segmentation faults or core dumps.

    Args:
        log_file_path: path to log file to check

    Returns:
        bool: True if no crashes found, False if crashes detected
    """
    try:
        with open(log_file_path, "r", encoding="utf-8") as log_file:
            content = log_file.read().lower()
            if "segmentation fault" in content or "core dumped" in content:
                return False
    except OSError:
        return False

    return True


def create_depth_image_bytes(
    width=DEFAULT_IMAGE_WIDTH,
    height=DEFAULT_IMAGE_HEIGHT,
    default_depth_mm=2000,
    row_depth_fn=None,
):
    """Build a 16UC1 depth buffer (little-endian uint16 millimeters).

    Args:
        width: image width in pixels
        height: image height in pixels
        default_depth_mm: uniform depth in millimeters when row_depth_fn is None
        row_depth_fn: optional callable(y, x) -> int depth in millimeters

    Returns:
        bytes: raw 16UC1 image data
    """
    if row_depth_fn is None:
        pixels = array.array("H", [default_depth_mm] * (width * height))
    else:
        pixels = array.array(
            "H",
            (
                max(0, min(65535, int(row_depth_fn(y, x))))
                for y in range(height)
                for x in range(width)
            ),
        )
    return pixels.tobytes()


def world_to_grid_cell(grid_msg, world_x, world_y):
    """Convert world (x, y) coordinates in meters to OccupancyGrid (gx, gy) indices.

    Args:
        grid_msg: nav_msgs.msg.OccupancyGrid
        world_x: x coordinate in map frame (meters)
        world_y: y coordinate in map frame (meters)

    Returns:
        tuple: (int, int) - (gx, gy) grid indices
    """
    res = grid_msg.info.resolution
    origin_x = grid_msg.info.origin.position.x
    origin_y = grid_msg.info.origin.position.y
    gx = int((world_x - origin_x) / res)
    gy = int((world_y - origin_y) / res)
    return gx, gy


def get_grid_patch_values(grid_msg, world_x, world_y, half_window=2):
    """Return OccupancyGrid cell values in a square patch around world (x, y).

    Args:
        grid_msg: nav_msgs.msg.OccupancyGrid
        world_x: center x coordinate in map frame (meters)
        world_y: center y coordinate in map frame (meters)
        half_window: patch radius in grid cells

    Returns:
        list[int]: cell values within the patch
    """
    cx, cy = world_to_grid_cell(grid_msg, world_x, world_y)
    width = grid_msg.info.width
    height = grid_msg.info.height
    values = []
    for dy in range(-half_window, half_window + 1):
        for dx in range(-half_window, half_window + 1):
            gx = cx + dx
            gy = cy + dy
            if 0 <= gx < width and 0 <= gy < height:
                values.append(grid_msg.data[gy * width + gx])
    return values


class FastMappingTestHarness(Node):  # pylint: disable=too-many-instance-attributes
    """ROS 2 test harness node for publishing synthetic sensor data and receiving maps."""

    def __init__(
        self,
        info_topic="camera/aligned_depth_to_color/camera_info",
        depth_topic="camera/aligned_depth_to_color/image_raw",
    ):
        super().__init__("fast_mapping_e2e_harness")

        sensor_qos = QoSProfile(
            history=HistoryPolicy.KEEP_LAST,
            depth=10,
            reliability=ReliabilityPolicy.RELIABLE,
            durability=DurabilityPolicy.VOLATILE,
        )
        map_qos = QoSProfile(
            history=HistoryPolicy.KEEP_LAST,
            depth=5,
            reliability=ReliabilityPolicy.RELIABLE,
            durability=DurabilityPolicy.TRANSIENT_LOCAL,
        )

        self.info_pub = self.create_publisher(CameraInfo, info_topic, sensor_qos)
        self.depth_pub = self.create_publisher(Image, depth_topic, sensor_qos)
        self.tf_pub = self.create_publisher(TFMessage, "/tf", sensor_qos)

        self.latest_map = None
        self.map_messages = []
        self.latest_fused_map = None
        self.fused_map_messages = []
        self.deleteall_received = False

        self.map_sub = self.create_subscription(
            OccupancyGrid, "/world/map", self._on_map, map_qos
        )
        self.fused_sub = self.create_subscription(
            MarkerArray, "/world/fused_map", self._on_fused_map, map_qos
        )

    def _on_map(self, msg):
        self.latest_map = msg
        self.map_messages.append(msg)

    def _on_fused_map(self, msg):
        for marker in msg.markers:
            if marker.action == Marker.DELETEALL:
                self.deleteall_received = True
        # Record non-empty ADD markers separately from initial/exit DELETEALL markers
        if any(
            m.action == Marker.ADD and len(m.points) > 0 for m in msg.markers
        ):
            self.latest_fused_map = msg
            self.fused_map_messages.append(msg)

    def publish_tf(  # pylint: disable=too-many-arguments,too-many-positional-arguments
        self,
        parent_frame=DEFAULT_MAP_FRAME,
        child_frame=DEFAULT_FRAME_ID,
        translation=(0.0, 0.0, 0.5),
        rotation=(0.0, 0.0, 0.0, 1.0),
        stamp=None,
    ):
        """Publish a transform on /tf."""
        if stamp is None:
            stamp = self.get_clock().now().to_msg()

        tf_stamped = TransformStamped()
        tf_stamped.header.stamp = stamp
        tf_stamped.header.frame_id = parent_frame
        tf_stamped.child_frame_id = child_frame
        tf_stamped.transform.translation.x = float(translation[0])
        tf_stamped.transform.translation.y = float(translation[1])
        tf_stamped.transform.translation.z = float(translation[2])
        tf_stamped.transform.rotation.x = float(rotation[0])
        tf_stamped.transform.rotation.y = float(rotation[1])
        tf_stamped.transform.rotation.z = float(rotation[2])
        tf_stamped.transform.rotation.w = float(rotation[3])

        tf_msg = TFMessage(transforms=[tf_stamped])
        self.tf_pub.publish(tf_msg)

    def publish_camera_frame(  # pylint: disable=too-many-arguments,too-many-positional-arguments
        self,
        depth_bytes,
        width=DEFAULT_IMAGE_WIDTH,
        height=DEFAULT_IMAGE_HEIGHT,
        fx=DEFAULT_FOCAL_LENGTH,
        fy=DEFAULT_FOCAL_LENGTH,
        frame_id=DEFAULT_FRAME_ID,
        encoding="16UC1",
        stamp=None,
    ):
        """Publish synchronized CameraInfo and depth Image with identical timestamps."""
        if stamp is None:
            stamp = self.get_clock().now().to_msg()

        info_msg = CameraInfo()
        info_msg.header.stamp = stamp
        info_msg.header.frame_id = frame_id
        info_msg.width = width
        info_msg.height = height
        ppx = width / 2.0
        ppy = height / 2.0
        info_msg.k = [fx, 0.0, ppx, 0.0, fy, ppy, 0.0, 0.0, 1.0]

        img_msg = Image()
        img_msg.header.stamp = stamp
        img_msg.header.frame_id = frame_id
        img_msg.width = width
        img_msg.height = height
        img_msg.encoding = encoding
        img_msg.is_bigendian = 0
        img_msg.step = width * 2 if depth_bytes else 0
        img_msg.data = depth_bytes

        self.info_pub.publish(info_msg)
        self.depth_pub.publish(img_msg)

    def stream_scene_until_mapped(
        self,
        depth_bytes,
        condition_fn,
        parent_frame=DEFAULT_MAP_FRAME,
        child_frame=DEFAULT_FRAME_ID,
        translation=(0.0, 0.0, 0.5),
        rotation=OPTICAL_TO_MAP_QUAT,
        width=DEFAULT_IMAGE_WIDTH,
        height=DEFAULT_IMAGE_HEIGHT,
        timeout=15.0,
        publish_period=0.15,
    ):  # pylint: disable=too-many-arguments,too-many-positional-arguments
        """Continuously publish TF + depth frames and spin until condition_fn(self) is True."""
        start_time = time.time()
        last_pub = 0.0
        while time.time() - start_time < timeout:
            now = time.time()
            if now - last_pub >= publish_period:
                stamp = self.get_clock().now().to_msg()
                self.publish_tf(
                    parent_frame=parent_frame,
                    child_frame=child_frame,
                    translation=translation,
                    rotation=rotation,
                    stamp=stamp,
                )
                self.publish_camera_frame(
                    depth_bytes=depth_bytes,
                    width=width,
                    height=height,
                    frame_id=child_frame,
                    stamp=stamp,
                )
                last_pub = now

            rclpy.spin_once(self, timeout_sec=0.05)
            if condition_fn(self):
                return True
        return False
