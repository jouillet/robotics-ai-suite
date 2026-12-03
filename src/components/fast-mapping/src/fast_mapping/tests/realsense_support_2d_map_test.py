#! /usr/bin/python3
# Copyright (C) 2025-2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0

"""E2E functional test validating FastMapping 2D and 3D map generation and parameter effects."""

import pytest
import rclpy
from visualization_msgs.msg import Marker

from test_helpers import (
    DEFAULT_IMAGE_HEIGHT,
    DEFAULT_IMAGE_WIDTH,
    OPTICAL_TO_MAP_QUAT,
    FastMappingTestHarness,
    check_fast_mapping_availability,
    create_depth_image_bytes,
    get_grid_patch_values,
    start_fast_mapping_node,
    terminate_process_gracefully,
    wait_for_process_ready,
)


@pytest.fixture(autouse=True)
def ros2_context_and_availability():
    """Verify fast_mapping_node availability and manage rclpy lifecycle."""
    is_available, error_message = check_fast_mapping_availability()
    if not is_available:
        pytest.fail(error_message)

    rclpy.init()
    try:
        yield
    finally:
        if rclpy.ok():
            rclpy.shutdown()


def _has_2d_and_3d_map(harness):
    """Return True once both a populated 2D grid (with occupied cells) and 3D markers arrive."""
    if harness.latest_map is None or harness.latest_fused_map is None:
        return False
    has_occupied_2d = any(cell == 100 for cell in harness.latest_map.data)
    has_free_2d = any(cell == 0 for cell in harness.latest_map.data)
    return has_occupied_2d and has_free_2d


def test_2d_and_3d_mapping_ground_truth_scene():
    """Verify FastMapping reconstructs known 2D occupancy and 3D voxel geometry from depth data.

    Scene setup:
    - Camera placed at (0.0, 0.0, 0.5) in the 'map' frame, looking along +X.
    - Flat vertical wall obstacle at X = 1.8m (depth = 1800mm).
    - Expected 2D OccupancyGrid (/world/map):
      * Metadata matches default config (frame_id='map', resolution=0.04m, 512x512).
      * Space between camera and wall (e.g. X = 0.8m, Y = 0.0m) is cleared as free (0).
      * Wall surface at X ~= 1.8m, Y = 0.0m is marked occupied (100).
      * Unobserved region behind the wall (e.g. X = 3.5m, Y = 0.0m) remains unknown (-1).
    - Expected 3D Volumetric Map (/world/fused_map):
      * Contains CUBE_LIST marker in 'map' frame with scale 0.04m.
      * Occupied voxel points cluster near X ~= 1.8m with populated Z-axis RGBA colors.
    """
    fm_process = start_fast_mapping_node()
    harness = FastMappingTestHarness()

    try:
        assert wait_for_process_ready(fm_process), "fast_mapping_node failed to start"

        wall_depth_mm = 1800  # 1.8 meters
        depth_bytes = create_depth_image_bytes(
            width=DEFAULT_IMAGE_WIDTH,
            height=DEFAULT_IMAGE_HEIGHT,
            default_depth_mm=wall_depth_mm,
        )

        mapped = harness.stream_scene_until_mapped(
            depth_bytes=depth_bytes,
            condition_fn=_has_2d_and_3d_map,
            translation=(0.0, 0.0, 0.5),
            rotation=OPTICAL_TO_MAP_QUAT,
            timeout=15.0,
        )
        assert mapped, "Timed out waiting for populated 2D and 3D maps from fast_mapping_node"
        assert fm_process.poll() is None, "fast_mapping_node exited unexpectedly"

        # 1. Validate 2D OccupancyGrid metadata
        grid = harness.latest_map
        assert grid.header.frame_id == "map"
        assert grid.info.resolution == pytest.approx(0.04, rel=1e-3)
        assert grid.info.width == 512
        assert grid.info.height == 512
        assert len(grid.data) == 512 * 512

        # 2. Validate 2D spatial layout (free raycast space, occupied wall, unknown beyond wall)
        free_patch = get_grid_patch_values(grid, world_x=0.8, world_y=0.0, half_window=2)
        assert 0 in free_patch, f"Expected free space (0) along ray at X=0.8m, got {free_patch}"
        assert 100 not in free_patch, f"Unexpected obstacle at X=0.8m: {free_patch}"

        wall_patch = get_grid_patch_values(grid, world_x=1.8, world_y=0.0, half_window=3)
        assert 100 in wall_patch, (
            f"Expected occupied wall cells (100) at X~=1.8m, got {wall_patch}"
        )

        behind_wall_patch = get_grid_patch_values(grid, world_x=3.5, world_y=0.0, half_window=2)
        assert all(cell == -1 for cell in behind_wall_patch), (
            f"Expected unknown space (-1) behind wall at X=3.5m, got {behind_wall_patch}"
        )

        # 3. Validate 3D volumetric fused map MarkerArray
        fused_msg = harness.latest_fused_map
        assert len(fused_msg.markers) >= 1
        cube_marker = fused_msg.markers[0]
        assert cube_marker.header.frame_id == "map"
        assert cube_marker.type == Marker.CUBE_LIST
        assert cube_marker.action == Marker.ADD
        assert cube_marker.scale.x == pytest.approx(0.04, rel=1e-3)
        assert len(cube_marker.points) > 0
        assert len(cube_marker.colors) == len(cube_marker.points)

        mean_x = sum(pt.x for pt in cube_marker.points) / len(cube_marker.points)
        assert mean_x == pytest.approx(1.8, abs=0.15), (
            f"Expected 3D occupied voxels centered near wall X=1.8m, got mean_x={mean_x:.3f}"
        )

    finally:
        harness.destroy_node()
        terminate_process_gracefully(fm_process)


def test_parameter_overrides_and_z_projection_filtering():
    """Verify custom ROS parameters control resolution, depth range, and 2D Z-slice bounds.

    Configures:
    - map_frame := 'odom_map'
    - voxel_size := 0.05
    - max_depth_range := 2.0
    - projection_min_z := 0.6
    - projection_max_z := 1.2

    Publishes a depth frame with camera at Z = 0.25m where:
    - All pixels are at depth 1.5m, which given the camera height and narrow vertical FOV
      places the 3D surface entirely below projection_min_z (0.6m), except when camera is raised.
    - First verifies that an obstacle at Z ~= 0.25m appears in 3D (/world/fused_map) but is
      excluded from the 2D slice (/world/map) when below projection_min_z (0.6m).
    - Then raises the camera to Z = 0.9m (inside [0.6, 1.2]) and verifies the obstacle is
      projected as occupied (100) into the 2D map.
    - Also verifies pixels beyond max_depth_range (2.5m > 2.0m) are ignored.
    """
    custom_params = {
        "map_frame": "odom_map",
        "voxel_size": 0.05,
        "max_depth_range": 2.0,
        "projection_min_z": 0.6,
        "projection_max_z": 1.2,
    }
    fm_process = start_fast_mapping_node(parameters=custom_params)
    harness = FastMappingTestHarness()

    try:
        assert wait_for_process_ready(fm_process), "fast_mapping_node failed to start"

        # Phase 1: Depth at 2500mm (2.5m) exceeds max_depth_range=2.0m -> no occupied voxels
        out_of_range_bytes = create_depth_image_bytes(default_depth_mm=2500)
        got_map = harness.stream_scene_until_mapped(
            depth_bytes=out_of_range_bytes,
            condition_fn=lambda h: h.latest_map is not None,
            parent_frame="odom_map",
            translation=(0.0, 0.0, 0.9),
            rotation=OPTICAL_TO_MAP_QUAT,
            timeout=10.0,
        )
        assert got_map, "Did not receive /world/map with custom parameters"
        assert harness.latest_map.header.frame_id == "odom_map"
        assert harness.latest_map.info.resolution == pytest.approx(0.05, rel=1e-3)
        assert 100 not in harness.latest_map.data, (
            "Depth beyond max_depth_range (2.5m > 2.0m) should not create occupied cells"
        )

        # Phase 2: Obstacle at 1.2m depth, camera at Z = 0.1m.
        # With fy=100, height=120, at 1.2m depth the frustum spans Z in [-0.62m, +0.82m]
        # Only fill bottom rows (y >= 60, corresponding to optical +Y -> map Z <= 0.1m)
        # so all 3D points lie at Z <= 0.1m, strictly below projection_min_z = 0.6m.
        low_obstacle_bytes = create_depth_image_bytes(
            row_depth_fn=lambda y, x: 1200 if y >= 60 else 0
        )
        harness.latest_fused_map = None
        harness.latest_map = None
        got_3d_only = harness.stream_scene_until_mapped(
            depth_bytes=low_obstacle_bytes,
            condition_fn=lambda h: (
                h.latest_fused_map is not None and h.latest_map is not None
            ),
            parent_frame="odom_map",
            translation=(0.0, 0.0, 0.1),
            rotation=OPTICAL_TO_MAP_QUAT,
            timeout=10.0,
        )
        assert got_3d_only, "Expected 3D fused map for low obstacle"
        assert all(
            pt.z < 0.6 for pt in harness.latest_fused_map.markers[0].points
        ), "Expected all 3D points to be below projection_min_z=0.6"
        assert 100 not in harness.latest_map.data, (
            "Obstacle strictly below projection_min_z should not be marked occupied in 2D map"
        )

        # Phase 3: Raise camera to Z = 0.9m (inside [0.6, 1.2] projection band) with 1.5m wall
        in_band_bytes = create_depth_image_bytes(default_depth_mm=1500)
        got_2d_occupied = harness.stream_scene_until_mapped(
            depth_bytes=in_band_bytes,
            condition_fn=lambda h: (
                h.latest_map is not None and 100 in h.latest_map.data
            ),
            parent_frame="odom_map",
            translation=(0.0, 0.0, 0.9),
            rotation=OPTICAL_TO_MAP_QUAT,
            timeout=10.0,
        )
        assert got_2d_occupied, (
            "Obstacle within [projection_min_z, projection_max_z] was not projected to 2D map"
        )
        wall_patch = get_grid_patch_values(
            harness.latest_map, world_x=1.5, world_y=0.0, half_window=3
        )
        assert 100 in wall_patch, f"Expected occupied cell at X~=1.5m, got {wall_patch}"

    finally:
        harness.destroy_node()
        terminate_process_gracefully(fm_process)
