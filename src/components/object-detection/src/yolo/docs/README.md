<!--
Copyright (C) 2025 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

# OpenVINO™ YOLOv8 Tutorial

This tutorial runs the ROS 2 OpenVINO™ YOLOv8 node. The node subscribes to one or more ROS 2 image topics, runs a detection, segmentation or pose model on a CPU or GPU, and publishes the annotated video and the detections.

## At a glance

| Item | Value |
| --- | --- |
| Tasks | Detection, segmentation, pose |
| Input | ROS 2 image topics: RGB, or RGB with depth |
| Devices | `CPU`, `GPU` |
| Results | `/<pipeline>/<image topic>/yolo_frame`, `yolo_msgs/msg/YoloFrame`, and the annotated video on `/<pipeline>/<image topic>/video` |
| Packages | `ros-<distro>-openvino-yolov8` and `ros-<distro>-openvino-yolov8-msgs` |
| Configuration | A `pipeline.toml` file |

```mermaid
flowchart LR
    camera["Camera node"] -->|"RGB and depth topics"| yolo["yolo node"]
    config["pipeline.toml"] --> yolo
    yolo --> video["/pipeline1/camera/color/image_raw/video"]
    yolo --> frame["/pipeline1/camera/color/image_raw/yolo_frame"]
    video --> rviz["RViz"]
    frame --> node["Your node"]
```

## YOLOv8 or YOLO26

This repository has two YOLO samples. Use this table to choose:

| Aspect | YOLOv8, this page | [YOLO26](../../yolo26/docs/README.md) |
| --- | --- | --- |
| Runs in | The `yolo` node of this repository | Pipelines of `openvino_node`, the ROS 2 OpenVINO toolkit |
| Tasks | Detection, segmentation, pose | Detection, instance and semantic segmentation, pose, oriented boxes, classification, depth |
| Input of the sample | Any ROS image topics, several streams, RGB and depth synchronization | The first USB camera |
| Configuration | `pipeline.toml` | Launch arguments and a pipeline YAML file |
| Result messages | `yolo_msgs/msg/YoloFrame` | `object_msgs` messages |
| Model | Downloaded and converted by the node at start | Exported once with a script |
| Needs the toolkit | No | Yes, 2026.5.0 or later |

## Prerequisites

- [Prepare the target system](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/)
- [Setup the Robotics AI Dev Kit APT Repositories](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#3-set-up-robotics-ai-suite-oneapi-and-graphics-apt-repositories)
- [Install OpenVINO™ Packages](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#4-install-openvino-packages)
- [Install Robotics AI Dev Kit Deb packages](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#6-install-robotics-ai-suite-deb-packages)
- [Install the Intel® NPU Driver on Intel® Core™ Ultra Processors (if applicable)](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#7-install-the-intel-npu-driver-on-intel-core-ultra-processors)

## Install the OpenVINO™ package

Follow the instructions on [Install OpenVINO™ Packages](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#4-install-openvino-packages) to install OpenVINO™.

## Install the Python packages (optional)

The Python packages are needed only when `model_path` is empty and the node must download and export a model. On Ubuntu 24.04, system Python is externally managed, so use a virtual environment. `openvino-dev` is not needed by this node and pulls legacy OpenVINO releases; the current package set uses `openvino` instead.

```bash
sudo apt install python3-full python3-venv
python3 -m venv ~/.venvs/yolo-openvino
source ~/.venvs/yolo-openvino/bin/activate
python -m pip install numpy pandas openvino ultralytics nncf onnx onnxruntime onnxslim
VENV_SITE_PACKAGES="$(python -c 'import site; print(site.getsitepackages()[0])')"
source /opt/ros/humble/setup.bash # replace humble with your ROS 2 distribution
export PYTHONPATH="${VENV_SITE_PACKAGES}${PYTHONPATH:+:${PYTHONPATH}}"
```

## Install the Debian packages

```bash
sudo apt install ros-humble-openvino-yolov8 ros-humble-openvino-yolov8-msgs
```

For ROS 2 Jazzy, replace `humble` in both package names with `jazzy`.
For ROS 2 Lyrical (Ubuntu 26.04), replace `humble` in both package names with `lyrical`.

The package installs the OpenVINO™ runtime that it is built with as a dependency: 2026.5.0 on Humble, Jazzy and Lyrical. This is the release that the ROS 2 OpenVINO toolkit 2026.5.0 uses. The runtime packages come from the Intel OpenVINO APT repository and can be installed next to another OpenVINO™ release.

## Run the demo with Intel® RealSense™ image topics

1. Create a configuration file named `pipeline.toml` in your current directory, with the example below. If the file is missing or invalid, `ros2 run yolo yolo` prints this example to the terminal.

   <details>
   <summary>Example pipeline.toml</summary>

   ```toml
   title = "Yolo Ros Node"

   [main]
   pipelines = ["pipeline1"] # names will be used to name output topics
   models = ["model1"]

   [model1]
   model_path = "" # if empty, model will be downloaded from ultralytics, otherwise provide path to .xml file or other format supported by OpenVINO
   model_path_bin = "" # use only if you want to provide your own model in OpenVINO format, and there you need to provide path to .bin file
   # following options are only used if model_path is empty
   task = "segmentation" # options: detection, segmentation, pose
   # w,h of internal resolution, input frames are resized
   # consider using smaller resolution for faster inference
   width = 640
   height = 480
   model_size = "n" # options: n, s, m, l, x (refer to ultralytics docs)
   half = true # use half precision


   [pipeline1]
   model = "model1" # model name from [main] section
   device = "CPU"  # options CPU, GPU (this is directly passed to OpenVINO)
   performance_mode = 1 # Performance mode 1=Latency, 2=Throughput, 3=Cumulative throughput
   priority = 1 # 0=Low, 1=Normal, 2=High
   precision = 1 #  0 = FP32, 1 = FP16 , this is passed as hint to OpenVINO
   num_requests = 1 # Number of inference requests (hint for OpenVINO) recommended 1 per input stream
   map_frame = "map" # setting is ignored if single topic is used, otherwise it will be used to synchronize camera location
   queue_size = 10
   workers = 2 # Aim for 2 workers per input stream
   max_fps = -1 # -1 for unlimited
   publish_video = true # publish video with detections
   publish_detections = true # publish detections (special message type), can be used to generate video with detections
   # use this if you don't have or don't need synchronized depth data
   rgb_topic = []
   rgb_topic_max_fps = [] # same length as rgb_topic, -1 for unlimited will assume -1 for all topics if not provided
   # depth is not used by yolo, but if provided this node will synchronize rgb and depth and transform to camera frame
   # this can be later used to place detections in 3D space
   # topics need to be provided in pairs
   rgbd_topic_rgb = ["/camera/color/image_raw"]
   rgbd_topic_depth = ["/camera/depth/image_raw"]
   rgbd_topic_max_fps = []
   ```

   </details>

2. Start the YOLO node in the first terminal:

   ```bash
   ros2 run yolo yolo --toml pipeline.toml
   ```

3. In a second terminal, start the RealSense camera:

   ```bash
   ros2 run realsense2_camera realsense2_camera_node --ros-args \
               -p depth_module.profile:=640x480x60 \
               -p rgb_camera.profile:=640x480x60 \
               -p align_depth.enable:=True \
               -r /camera/camera/color/image_raw:=/camera/color/image_raw \
               -r /camera/camera/color/camera_info:=/camera/color/camera_info \
               -r /camera/camera/aligned_depth_to_color/image_raw:=/camera/depth/image_raw \
               -r /camera/camera/aligned_depth_to_color/camera_info:=/camera/depth/camera_info
   ```

4. In a third terminal, open RViz:

   ```bash
   rviz2
   ```

   Add an Image display subscribed to `/pipeline1/camera/color/image_raw/video` to view the result.

Press `Ctrl+C` in each terminal to stop the processes.

## Configuration

The `[main]` section lists the pipelines and models. Each name refers to a section of the same name. The pipeline names are used in the output topics.

Keys of a model section:

| Key | Meaning |
| --- | --- |
| `model_path` | Path to your own model, an `.xml` file or another format that OpenVINO reads. When it is empty, the model is downloaded from Ultralytics and the keys below select it |
| `model_path_bin` | Path to the `.bin` file, only for your own model in OpenVINO format |
| `task` | `detection`, `segmentation` or `pose` |
| `width`, `height` | Resolution of the model input. Input frames are resized to it, and a smaller resolution gives faster inference |
| `model_size` | `n`, `s`, `m`, `l` or `x`, see the Ultralytics documentation |
| `half` | `true` to use half precision |

Keys of a pipeline section:

| Key | Meaning |
| --- | --- |
| `model` | Name of the model section |
| `device` | `CPU` or `GPU`, passed to OpenVINO |
| `performance_mode` | `1` latency, `2` throughput, `3` cumulative throughput |
| `priority` | `0` low, `1` normal, `2` high |
| `precision` | `0` FP32, `1` FP16, passed to OpenVINO as a hint |
| `num_requests` | Number of inference requests, a hint for OpenVINO. One for each input stream is recommended |
| `map_frame` | Frame used to synchronize the camera location. Ignored with a single topic |
| `queue_size` | Queue size, `10` by default |
| `workers` | Number of workers. Aim for two for each input stream |
| `max_fps` | Frame rate limit, `-1` for unlimited |
| `publish_video` | Publish the video with the detections drawn on it |
| `publish_detections` | Publish the detections as `yolo_msgs/msg/YoloFrame` |
| `rgb_topic` | Image topics without depth data |
| `rgb_topic_max_fps` | Frame rate limit for each entry of `rgb_topic`, `-1` for unlimited |
| `rgbd_topic_rgb`, `rgbd_topic_depth` | Pairs of color and depth topics. Depth is not used by YOLO: the node synchronizes both images and adds the camera transform, so that detections can be placed in 3D space later |
| `rgbd_topic_max_fps` | Frame rate limit for each pair |

## Topics

For each input topic, the node publishes two topics. With the example configuration:

| Topic | Type | Content |
| --- | --- | --- |
| `/pipeline1/camera/color/image_raw/video` | `sensor_msgs/msg/Image` | The image with the detections drawn on it |
| `/pipeline1/camera/color/image_raw/yolo_frame` | `yolo_msgs/msg/YoloFrame` | The detections, the original image and, with a depth topic, the depth image |

The names follow the pattern `/<pipeline name><input topic>/video` and `/<pipeline name><input topic>/yolo_frame`.

Check the results from another terminal:

```bash
ros2 topic hz /pipeline1/camera/color/image_raw/yolo_frame
ros2 interface show yolo_msgs/msg/YoloFrame
```

<details>
<summary>YoloFrame and YoloDetection messages</summary>

`YoloFrame`:

```text
std_msgs/Header header # Header timestamp should be acquisition time of image

sensor_msgs/Image rgb_image # Original image
sensor_msgs/Image depth_image # only if topic depth is provided

string task # "Detection", "Segmentation", or "Pose"

geometry_msgs/TransformStamped camera_transform # Camera transform captured at the time of image arrival

YoloDetection[] detections # Array of detections
```

`YoloDetection`:

```text
float32 confidence

# Coordinates of bounding box
uint32 x
uint32 y
uint32 height
uint32 width

string class_name

# Only used for Pose task
float32[] pose_xy #  X,Y of joints in image coordinates (17 total)
float32[] pose_visible # Probability of joint being visible

# Used only for segmentation; this is a flattened mask array the same size as the bounding box
float32[] mask
```

</details>

The same message structure is used for all three tasks. Fields that do not apply to a task are empty. For pose estimation, see this [diagram of COCO keypoints and their connections](https://www.researchgate.net/figure/Key-points-for-human-poses-according-to-the-COCO-output-format-R-L-right-left_fig3_353746430).

## Use the detections in your node

A minimal `rclpy` subscriber that logs each detection:

```python
import rclpy
from rclpy.node import Node

from yolo_msgs.msg import YoloFrame


class YoloListener(Node):

    def __init__(self):
        super().__init__('yolo_listener')
        self.create_subscription(
            YoloFrame, '/pipeline1/camera/color/image_raw/yolo_frame', self.on_frame, 10)

    def on_frame(self, msg):
        for detection in msg.detections:
            self.get_logger().info(
                f'{msg.task}: {detection.class_name} {detection.confidence:.2f} '
                f'at x={detection.x} y={detection.y}, '
                f'{detection.width}x{detection.height} pixels')


def main():
    rclpy.init()
    rclpy.spin(YoloListener())


if __name__ == '__main__':
    main()
```

## Models

When `model_path` is empty, the node downloads the model from Ultralytics at start and converts it. The result is kept in a `models` folder of the directory where you start the node, and is reused on the next start. With the example configuration, the file is `models/yolov8n-seg-480x640-True.onnx`.

YOLOv8 models require a commercial license from Ultralytics, see the [Ultralytics license](https://www.ultralytics.com/license). This package provides a way to run the model with OpenVINO™ and ROS 2. Models and weights are downloaded from Ultralytics.

The model must have a fixed input shape and 80 classes for detection or segmentation. Keep this in mind when providing fine-tuned models.

Automatic downloading of INT8 models is supported only for square input shapes and the detection task. This is a limitation of the Ultralytics/nncf libraries. You can still use a quantized model for another task or resolution by providing the model yourself.

## Other considerations

The input image resolution from the ROS 2 topic does not need to match the model input resolution. If the sizes differ, the image is resized using bicubic interpolation, and the model output is scaled back to the original image size.

Experiment with `performance_mode` and `num_requests` to find the right balance between latency and throughput for your workload. Throughput mode may increase throughput, but compare the results with your application's latency requirements.

## Troubleshooting

| Message or symptom | Cause | Fix |
| --- | --- | --- |
| `Parsing failed`, followed by an example configuration | `pipeline.toml` is missing or invalid | Create the file in the current directory, or pass its path with `--toml` |
| A Python `ModuleNotFoundError` for `ultralytics` at start | The Python packages for the automatic download are not installed | Install the Python packages, or set `model_path` to your own model |
| No image in RViz | The Image display uses another topic than the node publishes | Run `ros2 topic list` and select the topic that ends in `/video` |
| No output topics at all | The node receives no images | Check that the topics in `pipeline.toml` match the camera topics, with `ros2 topic hz` |

## Next steps

- Try the [YOLO26 pipelines](../../yolo26/docs/README.md) for more tasks.
- Go back to the [overview of all samples](../../../README.md#samples-at-a-glance).
