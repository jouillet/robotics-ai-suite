#! /usr/bin/python3
# Copyright (C) 2025-2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0

"""Test to verify FastMapping handles empty/malformed Image messages and continues mapping."""

import time
import pytest
import rclpy

from test_helpers import (
    OPTICAL_TO_MAP_QUAT,
    FastMappingTestHarness,
    check_fast_mapping_availability,
    create_depth_image_bytes,
    start_fast_mapping_node,
    terminate_process_gracefully,
    wait_for_process_ready,
)


@pytest.fixture(autouse=True)
def verify_unhappy_path_context():
    """Check if fast_mapping_node is available via ros2 run and manage rclpy context."""
    # noqa: E302  # pylint: disable=R0801
    is_available, error_message = check_fast_mapping_availability()
    if not is_available:
        pytest.fail(error_message)

    rclpy.init()
    try:
        yield
    finally:
        if rclpy.ok():
            rclpy.shutdown()


# pylint: disable=duplicate-code
def test_fast_mapping_handles_empty_image_messages():
    """Test that FastMapping ignores empty/uninitialized Image frames and processes valid ones."""
    fm_process = start_fast_mapping_node()
    harness = FastMappingTestHarness()

    try:
        assert wait_for_process_ready(fm_process), "fast_mapping_node failed to start"

        # 1. Send synchronized CameraInfo + empty Image (0x0, empty data, invalid encoding)
        for _ in range(5):
            stamp = harness.get_clock().now().to_msg()
            harness.publish_tf(
                translation=(0.0, 0.0, 0.5),
                rotation=OPTICAL_TO_MAP_QUAT,
                stamp=stamp,
            )
            harness.publish_camera_frame(
                depth_bytes=b"",
                width=0,
                height=0,
                encoding="",
                stamp=stamp,
            )
            rclpy.spin_once(harness, timeout_sec=0.05)
            time.sleep(0.05)

        assert fm_process.poll() is None, (
            "fast_mapping_node crashed on empty synchronized Image message"
        )

        # 2. Follow up with valid depth frames to verify the worker pipeline is not wedged
        valid_depth = create_depth_image_bytes(default_depth_mm=1800)
        mapped = harness.stream_scene_until_mapped(
            depth_bytes=valid_depth,
            condition_fn=lambda h: (
                h.latest_map is not None and 100 in h.latest_map.data
            ),
        )
        assert mapped, (
            "fast_mapping_node failed to produce occupancy map after receiving empty Image frames"
        )
        assert fm_process.poll() is None, "fast_mapping_node crashed during test"

    finally:
        harness.destroy_node()
        terminate_process_gracefully(fm_process)
