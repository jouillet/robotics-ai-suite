<!--
Copyright (C) 2025 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

# OpenVINO™ Object Detection Tutorial

This tutorial runs object detection on a sample image with the ROS 2 OpenVINO™ node. You choose the inference device with one launch argument, see the result in `rqt_image_view` or in the terminal, and read the detections from a ROS topic.

## At a glance

| Item | Value |
| --- | --- |
| Task | Object detection with `ssdlite_mobilenet_v2`, trained on COCO |
| Input | `coco_bike.jpg`, installed with the package |
| Devices | `AUTO` (default), `GPU`, `NPU`, `CPU` |
| Result | `/ros2_openvino_toolkit/detected_objects`, `object_msgs/msg/ObjectsInBoxes` |
| Package | `ros-<distro>-object-detection-tutorial` |
| Needs | ROS 2 OpenVINO toolkit 2026.5.0 or later, and network access on the first launch |

```mermaid
flowchart LR
    image["coco_bike.jpg"] --> pipeline["openvino_node pipeline"]
    pipeline --> objects["/ros2_openvino_toolkit/detected_objects"]
    pipeline --> annotated["/ros2_openvino_toolkit/image_rviz"]
    annotated --> viewer["rqt_image_view or RViz"]
    objects --> printer["Terminal output in headless mode"]
    objects --> node["Your node"]
```

## Source Code

The source code of this component can be found here:
[Object-Detection](https://github.com/open-edge-platform/edge-ai-suites/tree/main/robotics-ai-suite/components/object-detection)

## Prerequisites

- [Prepare the target system](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/)
- [Setup the Robotics AI Dev Kit APT Repositories](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#3-set-up-robotics-ai-suite-oneapi-and-graphics-apt-repositories)
- [Install OpenVINO™ Packages](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#4-install-openvino-packages)
- [Install Robotics AI Dev Kit Deb packages](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#6-install-robotics-ai-suite-deb-packages)
- [Install the Intel® NPU Driver on Intel® Core™ Ultra Processors (if applicable)](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#7-install-the-intel-npu-driver-on-intel-core-ultra-processors)

The device check and `device:=AUTO` use the OpenVINO™ Python module. Without it, the tutorial still starts, see [Troubleshooting](#troubleshooting).

## Install the tutorial package

```bash
sudo apt install ros-humble-object-detection-tutorial
```

For ROS 2 Jazzy, replace `humble` in the package name with `jazzy`.
For ROS 2 Lyrical (Ubuntu 26.04), replace `humble` in the package name with `lyrical`.

The package installs the ROS 2 OpenVINO™ toolkit (`ros-<distro>-openvino-node`, 2026.5.0 or later) and its object messages as dependencies. The toolkit recommends the viewers, `ros-<distro>-rqt-image-view` and `ros-<distro>-rviz2`, so APT installs them with it by default.

## Run the demo

```bash
ros2 launch object_detection_tutorial openvino_object_detection.launch.py
```

On the first launch, the tutorial fetches its model: it downloads the TensorFlow `ssdlite_mobilenet_v2` model and converts it to OpenVINO IR format. This needs network access and takes a few minutes. Later launches start directly. See [Models](#models) for the location and for machines without network access.

To select the inference device, add the `device` argument:

```bash
ros2 launch object_detection_tutorial openvino_object_detection.launch.py device:=NPU
```

| `device` | Inference runs on |
| --- | --- |
| `AUTO` (default) | The first available of GPU, NPU and CPU |
| `GPU` | The integrated or discrete GPU |
| `NPU` | The NPU of Intel® Core™ Ultra processors. The model backbone runs on the NPU and its post-processing on the CPU |
| `CPU` | The CPU |

> [!NOTE]
> If the selected device is not available, the tutorial stops and lists the devices that OpenVINO can use.

## Launch arguments

| Argument | Values | Default | Effect |
| --- | --- | --- | --- |
| `device` | `AUTO`, `GPU`, `NPU`, `CPU` | `AUTO` | Selects the inference device |
| `viewer` | `rqt`, `rviz2`, `none` | `rqt` | Selects the viewer for the annotated image: `rqt_image_view`, RViz, or no viewer |
| `headless` | `auto`, `true`, `false` | `auto` | Runs without a viewer, see [Run without a display](#run-without-a-display) |

The environment variable `OPENVINO_TOOLKIT_DIR` selects the directory that holds the models.

## Expected output

With a display, `rqt_image_view` opens and shows the image with a box, a label and a confidence for each detected object:

![The sample image with detected objects](images/Object_detection.png)

To use RViz instead, add `viewer:=rviz2`. With `viewer:=none`, no viewer is started, and the annotated image is still published on its topic.

To stop the application, press `Ctrl+C` in the terminal running the launch command.

## Run without a display

On a system without a display, for example over SSH, the launch file runs in headless mode: no viewer is started, and the detections are printed to the terminal about once per second, in a line like this:

```text
[print_detections.py-2] 215 msg/s | car 0.84, dog 0.75, car 0.67, bicycle 0.66, bicycle 0.60
```

The `headless` launch argument controls this:

- `headless:=auto` (default): headless when neither `DISPLAY` nor `WAYLAND_DISPLAY` is set, or the X display cannot be opened
- `headless:=true`: always headless, even with a display
- `headless:=false`: always start the viewer; stops with an error when no display is available

For example, to run on the CPU without a viewer:

```bash
ros2 launch object_detection_tutorial openvino_object_detection.launch.py device:=CPU headless:=true
```

## Topics

| Topic | Type | Content |
| --- | --- | --- |
| `/ros2_openvino_toolkit/detected_objects` | `object_msgs/msg/ObjectsInBoxes` | Label, confidence and region of interest of each detected object |
| `/ros2_openvino_toolkit/image_rviz` | `sensor_msgs/msg/Image` | The image with the detections drawn on it |

Check the results from a second terminal:

```bash
ros2 topic hz /ros2_openvino_toolkit/detected_objects
ros2 topic echo --once /ros2_openvino_toolkit/detected_objects
ros2 interface show object_msgs/msg/ObjectsInBoxes
```

## Use the detections in your node

A minimal `rclpy` subscriber that logs each detection:

```python
import rclpy
from rclpy.node import Node

from object_msgs.msg import ObjectsInBoxes


class DetectionListener(Node):

    def __init__(self):
        super().__init__('detection_listener')
        self.create_subscription(
            ObjectsInBoxes, '/ros2_openvino_toolkit/detected_objects', self.on_detections, 10)

    def on_detections(self, msg):
        for box in msg.objects_vector:
            roi = box.roi
            self.get_logger().info(
                f'{box.object.object_name} {box.object.probability:.2f} '
                f'at x={roi.x_offset} y={roi.y_offset}, {roi.width}x{roi.height} pixels')


def main():
    rclpy.init()
    rclpy.spin(DetectionListener())


if __name__ == '__main__':
    main()
```

The script that prints the detections in headless mode, [print_detections.py](../scripts/print_detections.py), is a complete example.

## Models

The model is stored as `models/convert/public/ssdlite_mobilenet_v2/FP16/ssdlite_mobilenet_v2.xml` in the models directory of the toolkit. That directory is the first of these that applies:

1. `$OPENVINO_TOOLKIT_DIR`, when the variable is set.
2. `~/.local/share/openvino_toolkit`, when it contains a `models` folder.
3. `/opt/openvino_toolkit`, when it contains a `models` folder.
4. `~/.local/share/openvino_toolkit` otherwise.

When the model is missing, the launch file gets it with `setup_models.sh` of `openvino_node`. The conversion creates a Python virtual environment in the `venv` folder of the same directory.

<details>
<summary>Machines without network access</summary>

Fetch the model on a machine with network access:

```bash
ros2 run openvino_node setup_models.sh --sample pipeline_object
```

Copy `~/.local/share/openvino_toolkit/models` to the target machine, for example to `/data/openvino_toolkit/models`, and set the variable before you launch:

```bash
export OPENVINO_TOOLKIT_DIR=/data/openvino_toolkit
```

</details>

The label file is installed with the package. It lists the COCO class names in the order of the class ids of the model.

## Troubleshooting

| Message or symptom | Cause | Fix |
| --- | --- | --- |
| `openvino_node has no setup_models.sh` | The installed toolkit is older than 1.1.0 | Check `apt policy ros-<distro>-openvino-node` and upgrade the package to 2026.5.0 or later |
| `Could not get the model ...` | No network access or proxy, or the models directory is not writable | Set `http_proxy` and `https_proxy` and run the command that the message prints, or set `OPENVINO_TOOLKIT_DIR` |
| `Device 'NPU' is not available on this system` | OpenVINO does not list the device | Install the driver from the prerequisites, or use `device:=AUTO` |
| `Unsupported device` | The value is not `AUTO`, `GPU`, `NPU` or `CPU` | Use one of these values |
| `Could not list OpenVINO devices; starting without a device check.` | The OpenVINO Python module is not installed | The launch continues, and `device:=AUTO` passes `AUTO:GPU,CPU` to OpenVINO, which leaves out the NPU. Install the OpenVINO Python module, or select `device:=NPU` |
| `headless:=false, but no display is available` | No X11 or Wayland display can be opened | Use `headless:=auto` or `headless:=true` |
| `viewer:=rqt needs ros-<distro>-rqt-image-view, which is not installed` | The viewers are recommended packages of `ros-<distro>-openvino-node`, and the toolkit was installed without them | Install the package, or use `viewer:=none` |

## Next steps

- Run the [segmentation tutorial](../../segmentation_realsense_tutorial/docs/README.md) with a camera.
- Try the [YOLO26 pipelines](../../yolo26/docs/README.md) for more tasks.
- Adapt the pipeline: the [YAML configuration guide](https://github.com/intel/ros2_openvino_toolkit/blob/jazzy/2026.5.0/doc/quick_start/yaml_configuration_guide.md) of the toolkit describes inputs, inferences and outputs.
- Go back to the [overview of all samples](../../../README.md#samples-at-a-glance).
