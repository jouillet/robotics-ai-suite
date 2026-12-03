<!--
Copyright (C) 2025 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

# OpenVINO™ Tutorial with Segmentation

This tutorial runs semantic segmentation with the ROS 2 OpenVINO™ node on the images of an Intel® RealSense™ camera. The launch file starts the camera, the segmentation pipeline and `rqt_image_view`, and the results are published on a ROS topic.

## At a glance

| Item | Value |
| --- | --- |
| Task | Semantic segmentation with `deeplabv3` |
| Input | Color image of an Intel® RealSense™ camera, `/camera/color/image_raw` |
| Devices | `AUTO` (default), `GPU`, `CPU` |
| Result | `/ros2_openvino_toolkit/segmented_objects`, `object_msgs/msg/ObjectsInMasks` |
| Package | `ros-<distro>-segmentation-realsense-tutorial` |
| Needs | ROS 2 OpenVINO toolkit 2026.5.0 or later, a RealSense camera, and network access on the first launch |

```mermaid
flowchart LR
    camera["realsense2_camera"] -->|"/camera/color/image_raw"| pipeline["openvino_node pipeline"]
    pipeline --> objects["/ros2_openvino_toolkit/segmented_objects"]
    pipeline --> annotated["/ros2_openvino_toolkit/image_rviz"]
    annotated --> viewer["rqt_image_view or RViz"]
    objects --> node["Your node"]
```

> [!IMPORTANT]
> The result topic was `/ros2_openvino_toolkit/segmented_obejcts` in earlier releases. Update your subscribers to `/ros2_openvino_toolkit/segmented_objects`.

## Prerequisites

- [Prepare the target system](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/)
- [Setup the Robotics AI Dev Kit APT Repositories](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#3-set-up-robotics-ai-suite-oneapi-and-graphics-apt-repositories)
- [Install OpenVINO™ Packages](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#4-install-openvino-packages)
- [Install Robotics AI Dev Kit Deb packages](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#6-install-robotics-ai-suite-deb-packages)
- [Install the Intel® NPU Driver on Intel® Core™ Ultra Processors (if applicable)](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#7-install-the-intel-npu-driver-on-intel-core-ultra-processors)

Connect the RealSense camera before you launch the tutorial.

## Install the tutorial package

```bash
sudo apt install ros-humble-segmentation-realsense-tutorial
```

For ROS 2 Jazzy, replace `humble` in the package name with `jazzy`.
For ROS 2 Lyrical (Ubuntu 26.04), replace `humble` in the package name with `lyrical`.

The package installs the ROS 2 OpenVINO™ toolkit (`ros-<distro>-openvino-node`, 2026.5.0 or later) and the RealSense camera node as dependencies. The toolkit recommends the viewers, `ros-<distro>-rqt-image-view` and `ros-<distro>-rviz2`, so APT installs them with it by default.

## Run the demo

```bash
ros2 launch segmentation_realsense_tutorial openvino_segmentation.launch.py
```

On the first launch, the tutorial fetches its model: it downloads the TensorFlow `deeplabv3` model and converts it to OpenVINO IR format. This needs network access and takes a few minutes. Later launches start directly. See [Models](#models) for the location and for machines without network access.

To select the inference device, add the `device` argument:

```bash
ros2 launch segmentation_realsense_tutorial openvino_segmentation.launch.py device:=CPU
```

| `device` | Inference runs on |
| --- | --- |
| `AUTO` (default) | The GPU, and the CPU when no GPU is available (`AUTO:GPU,CPU`) |
| `GPU` | The integrated or discrete GPU |
| `CPU` | The CPU |

> [!NOTE]
> If the selected device is not available, the tutorial stops and lists the devices that OpenVINO can use.

## Launch arguments

| Argument | Values | Default | Effect |
| --- | --- | --- | --- |
| `device` | `AUTO`, `GPU`, `CPU` | `AUTO` | Selects the inference device |
| `viewer` | `rqt`, `rviz2`, `none` | `rqt` | Selects the viewer for the annotated image: `rqt_image_view`, RViz, or no viewer |
| `headless` | `auto`, `true`, `false` | `auto` | Runs without a viewer, see [Run without a display](#run-without-a-display) |

The environment variable `OPENVINO_TOOLKIT_DIR` selects the directory that holds the models.

## Expected output

With a display, `rqt_image_view` opens and shows the camera image with the segmented areas drawn on it.

To use RViz instead, add `viewer:=rviz2`. With `viewer:=none`, no viewer is started, and the annotated image is still published on its topic.

To stop the application, press `Ctrl+C` in the terminal running the launch command.

## Run without a display

On a system without a display, for example over SSH, the launch file runs in headless mode and does not start a viewer. The `headless` launch argument controls this:

- `headless:=auto` (default): headless when neither `DISPLAY` nor `WAYLAND_DISPLAY` is set, or the X display cannot be opened
- `headless:=true`: always headless, even with a display
- `headless:=false`: always start the viewer; stops with an error when no display is available

To see the segmentation results in headless mode, run:

```bash
ros2 topic echo /ros2_openvino_toolkit/segmented_objects | grep -E "object_name|probability"
```

## Topics

| Topic | Type | Content |
| --- | --- | --- |
| `/ros2_openvino_toolkit/segmented_objects` | `object_msgs/msg/ObjectsInMasks` | Name, probability, region of interest and mask of each segmented object |
| `/ros2_openvino_toolkit/image_rviz` | `sensor_msgs/msg/Image` | The camera image with the segmentation drawn on it |
| `/camera/color/image_raw` | `sensor_msgs/msg/Image` | The camera image that the pipeline reads |

Check the results from a second terminal:

```bash
ros2 topic hz /ros2_openvino_toolkit/segmented_objects
ros2 interface show object_msgs/msg/ObjectsInMasks
```

## Use the results in your node

A minimal `rclpy` subscriber that logs each segmented object:

```python
import rclpy
from rclpy.node import Node

from object_msgs.msg import ObjectsInMasks


class SegmentationListener(Node):

    def __init__(self):
        super().__init__('segmentation_listener')
        self.create_subscription(
            ObjectsInMasks, '/ros2_openvino_toolkit/segmented_objects', self.on_objects, 10)

    def on_objects(self, msg):
        for obj in msg.objects_vector:
            roi = obj.roi
            self.get_logger().info(
                f'{obj.object_name} {obj.probability:.2f} '
                f'at x={roi.x_offset} y={roi.y_offset}, {roi.width}x{roi.height} pixels, '
                f'mask with {len(obj.mask_array)} values')


def main():
    rclpy.init()
    rclpy.spin(SegmentationListener())


if __name__ == '__main__':
    main()
```

`mask_array` holds the mask of the object row by row.

## Models

The model is stored as `models/convert/public/deeplabv3/FP16/deeplabv3.xml` in the models directory of the toolkit. That directory is the first of these that applies:

1. `$OPENVINO_TOOLKIT_DIR`, when the variable is set.
2. `~/.local/share/openvino_toolkit`, when it contains a `models` folder.
3. `/opt/openvino_toolkit`, when it contains a `models` folder.
4. `~/.local/share/openvino_toolkit` otherwise.

When the model is missing, the launch file gets it with `setup_models.sh` of `openvino_node`. The conversion creates a Python virtual environment in the `venv` folder of the same directory.

<details>
<summary>Machines without network access</summary>

Fetch the model on a machine with network access:

```bash
ros2 run openvino_node setup_models.sh --sample pipeline_segmentation
```

Copy `~/.local/share/openvino_toolkit/models` to the target machine, for example to `/data/openvino_toolkit/models`, and set the variable before you launch:

```bash
export OPENVINO_TOOLKIT_DIR=/data/openvino_toolkit
```

</details>

## Troubleshooting

| Message or symptom | Cause | Fix |
| --- | --- | --- |
| `openvino_node has no setup_models.sh` | The installed toolkit is older than 1.1.0 | Check `apt policy ros-<distro>-openvino-node` and upgrade the package to 2026.5.0 or later |
| `Could not get the model ...` | No network access or proxy, or the models directory is not writable | Set `http_proxy` and `https_proxy` and run the command that the message prints, or set `OPENVINO_TOOLKIT_DIR` |
| `Device 'GPU' is not available on this system` | OpenVINO does not list the device | Install the GPU driver, or use `device:=AUTO` or `device:=CPU` |
| `Unsupported device` | The value is not `AUTO`, `GPU` or `CPU` | Use one of these values |
| Nothing arrives on `/ros2_openvino_toolkit/segmented_objects` | The camera publishes no images | Check the camera connection and `ros2 topic hz /camera/color/image_raw` |
| Nothing arrives on `/ros2_openvino_toolkit/segmented_obejcts` | The topic was renamed | Subscribe to `/ros2_openvino_toolkit/segmented_objects` |
| `headless:=false, but no display is available` | No X11 or Wayland display can be opened | Use `headless:=auto` or `headless:=true` |
| `viewer:=rqt needs ros-<distro>-rqt-image-view, which is not installed` | The viewers are recommended packages of `ros-<distro>-openvino-node`, and the toolkit was installed without them | Install the package, or use `viewer:=none` |

## Next steps

- Try instance and semantic segmentation with the [YOLO26 pipelines](../../yolo26/docs/README.md).
- Run the [object detection tutorial](../../object_detection_tutorial/docs/README.md), which needs no camera.
- Adapt the pipeline: the [YAML configuration guide](https://github.com/intel/ros2_openvino_toolkit/blob/jazzy/2026.5.0/doc/quick_start/yaml_configuration_guide.md) of the toolkit describes inputs, inferences and outputs.
- Go back to the [overview of all samples](../../../README.md#samples-at-a-glance).
