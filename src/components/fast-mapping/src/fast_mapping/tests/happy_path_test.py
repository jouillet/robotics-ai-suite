#! /usr/bin/python3
# Copyright (C) 2025-2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0

"""Test that FastMapping handles empty CameraInfo and missing TF transforms, then recovers."""

import time
import pytest
import rclpy

from test_helpers import (
    FastMappingTestHarness,
    check_fast_mapping_availability,
    create_depth_image_bytes,
    start_fast_mapping_node,
    terminate_process_gracefully,
    wait_for_process_ready,
)


@pytest.fixture(autouse=True)
def verify_node_and_ros_context():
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


def test_fast_mapping_handles_missing_tf_and_recovers():
    """Test that FastMapping survives frames without TF or with zero intrinsics and recovers."""
    fm_process = start_fast_mapping_node(parameters={"tf_delay": 0.1})
    harness = FastMappingTestHarness()

    try:
        assert wait_for_process_ready(fm_process), "fast_mapping_node failed to start"

        depth_bytes = create_depth_image_bytes(default_depth_mm=1800)

        # 1. Publish synchronized frames WITHOUT any TF published yet.
        # FastMappingNode::getPoseFromTf should catch tf2::TransformException and not crash.
        for _ in range(3):
            harness.publish_camera_frame(depth_bytes=depth_bytes)
            rclpy.spin_once(harness, timeout_sec=0.05)
            time.sleep(0.1)

        assert fm_process.poll() is None, "fast_mapping_node crashed when TF was missing"

        # 2. Now publish valid TF + synchronized frames and verify the node recovers and maps.
        recovered = harness.stream_scene_until_mapped(
            depth_bytes=depth_bytes,
            condition_fn=lambda h: (
                h.latest_map is not None and 100 in h.latest_map.data
            ),
        )
        assert recovered, (
            "fast_mapping_node failed to recover and publish map after TF became available"
        )
        assert fm_process.poll() is None, "fast_mapping_node crashed during recovery"

    finally:
        harness.destroy_node()
        terminate_process_gracefully(fm_process)
