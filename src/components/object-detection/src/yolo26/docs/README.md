<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

# OpenVINO™ YOLO26 Tutorial

This tutorial runs the Ultralytics YOLO26 pipelines of the ROS 2 OpenVINO™ toolkit on the images of a USB camera. Seven tasks are available, from object detection to depth estimation, and each one publishes its results on a ROS topic.

The `ros-<distro>-openvino-yolo26` package contains no code of its own. It installs the toolkit, the object messages and what the model export needs. You launch the pipelines of `openvino_node` directly.

## At a glance

| Item | Value |
| --- | --- |
| Tasks | Object detection, instance segmentation, keypoint detection, oriented bounding boxes, classification, semantic segmentation, depth estimation |
| Input | The first USB camera |
| Devices | `CPU` in the sample configuration. `device:=` accepts any OpenVINO device, for example `GPU` or `NPU` |
| Results | One topic for each task under `/ros2_openvino_toolkit/`, see [Tasks](#tasks) |
| Package | `ros-<distro>-openvino-yolo26` |
| Needs | ROS 2 OpenVINO toolkit 2026.5.0 or later, a USB camera, and network access and about 2 GB of disk space for the model export |

```mermaid
flowchart LR
    export["setup_models.sh"] --> models["Models directory"]
    models --> pipeline["openvino_node YOLO26 pipeline"]
    usb["USB camera"] --> pipeline
    pipeline --> result["Result topic of the task"]
    pipeline --> annotated["/ros2_openvino_toolkit/image_rviz"]
    annotated --> viewer["rqt_image_view or RViz"]
    result --> node["Your node"]
```

If you are unsure whether to use YOLO26 or the YOLOv8 node of this repository, see [YOLOv8 or YOLO26](../../yolo/docs/README.md#yolov8-or-yolo26).

## Tasks

| Task | Launch file | Model | Result topic | Message |
| --- | --- | --- | --- | --- |
| Object detection | `pipeline_yolo26_detection.launch.py` | `yolo26n` | `/ros2_openvino_toolkit/detected_objects` | `object_msgs/msg/ObjectsInBoxes` |
| Instance segmentation | `pipeline_yolo26_segmentation.launch.py` | `yolo26n-seg` | `/ros2_openvino_toolkit/segmented_objects` | `object_msgs/msg/ObjectsInMasks` |
| Keypoint detection (pose) | `pipeline_yolo26_pose.launch.py` | `yolo26n-pose` | `/ros2_openvino_toolkit/detected_keypoints` | `object_msgs/msg/ObjectsWithKeypoints` |
| Oriented bounding boxes | `pipeline_yolo26_obb.launch.py` | `yolo26n-obb` | `/ros2_openvino_toolkit/detected_oriented_objects` | `object_msgs/msg/ObjectsInOrientedBoxes` |
| Classification | `pipeline_yolo26_classification.launch.py` | `yolo26n-cls` | `/ros2_openvino_toolkit/classified_objects` | `object_msgs/msg/Objects` |
| Semantic segmentation | `pipeline_yolo26_semantic.launch.py` | `yolo26n-sem` | `/ros2_openvino_toolkit/segmented_objects` | `object_msgs/msg/ObjectsInMasks` |
| Depth estimation | `pipeline_yolo26_depth.launch.py` | `yolo26n-depth` | `/ros2_openvino_toolkit/depth_image` | `sensor_msgs/msg/Image`, `32FC1`, in meters |

All pipelines also publish the annotated camera image on `/ros2_openvino_toolkit/image_rviz`.

## Prerequisites

- [Prepare the target system](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/)
- [Setup the Robotics AI Dev Kit APT Repositories](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#3-set-up-robotics-ai-suite-oneapi-and-graphics-apt-repositories)
- [Install OpenVINO™ Packages](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#4-install-openvino-packages)
- [Install the Intel® NPU Driver on Intel® Core™ Ultra Processors (if applicable)](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/step_by_step/#7-install-the-intel-npu-driver-on-intel-core-ultra-processors)

Connect a USB camera before you launch a pipeline.

> [!WARNING]
> The YOLO26 code and weights are provided by Ultralytics under [AGPL-3.0 or an Enterprise license](https://www.ultralytics.com/license). The export script downloads them to your machine. They are not part of this repository or its Debian packages. Check that the license fits your use.

## Install the package

```bash
sudo apt install ros-humble-openvino-yolo26
```

For ROS 2 Jazzy, replace `humble` in the package name with `jazzy`.
For ROS 2 Lyrical (Ubuntu 26.04), replace `humble` in the package name with `lyrical`.

## Run object detection

1. Export the model. The first export creates a Python virtual environment with the `ultralytics` package, which takes a few minutes and about 2 GB of disk space.

   ```bash
   ros2 run openvino_node setup_models.sh --sample pipeline_yolo26_detection
   ```

2. Launch the pipeline:

   ```bash
   ros2 launch openvino_node pipeline_yolo26_detection.launch.py
   ```

   `rqt_image_view` opens and shows the camera image with the detections drawn on it.

3. Check the results from a second terminal:

   ```bash
   ros2 topic hz /ros2_openvino_toolkit/detected_objects
   ```

> [!TIP]
> Add `fetch_models:=true` to the launch command to export a missing model before the pipeline starts. Then step 1 is not needed.

## Run the other tasks

Every task follows the same two commands. Replace `<task>` with `detection`, `segmentation`, `pose`, `obb`, `classification`, `semantic` or `depth`:

```text
ros2 run openvino_node setup_models.sh --sample pipeline_yolo26_<task>
ros2 launch openvino_node pipeline_yolo26_<task>.launch.py
```

For example, keypoint detection on the GPU:

```bash
ros2 run openvino_node setup_models.sh --sample pipeline_yolo26_pose
ros2 launch openvino_node pipeline_yolo26_pose.launch.py device:=GPU
```

To export the models of all tasks at once:

```bash
ros2 run openvino_node export_yolo26.sh --tasks all
```

Things to know about some tasks:

| Task | Note |
| --- | --- |
| Oriented bounding boxes | The pretrained model is trained on aerial images (DOTA), so it gives few results on other images |
| Semantic segmentation | The pretrained model is trained on street scenes (Cityscapes), so it gives few results on other images |
| Classification | The result holds the classes with a probability above `confidence_threshold` of the YAML file, at most five, most probable first |
| Depth estimation | The result is an image with one `float32` depth value in meters for each pixel |

## Launch arguments

| Argument | Values | Default | Effect |
| --- | --- | --- | --- |
| `device` | Any OpenVINO device, for example `CPU`, `GPU`, `NPU`, `AUTO` | The `engine:` value of the YAML file | Selects the inference device of all models of the pipeline |
| `viewer` | `rqt`, `rviz2`, `none` | `rqt` | Selects the viewer for the annotated image |
| `fetch_models` | `true` | Not set | Exports the missing models before the pipeline starts |
| `yaml_path` | Path of a pipeline YAML file | The sample file of the task | Runs your own pipeline configuration, see [Use another model size or your own model](#use-another-model-size-or-your-own-model) |

The device that is used is printed at start and drawn on the annotated image.

## Models

`setup_models.sh` exports the YOLO26 models with `export_yolo26.sh`. You can also run that script directly:

| Option | Values | Default |
| --- | --- | --- |
| `--tasks` | Comma-separated list of `detect`, `segment`, `pose`, `obb`, `classify`, `semantic`, `depth`, or `all` | `detect` |
| `--size` | `n`, `s`, `m`, `l`, `x` | `n` |
| `--precision` | `FP32`, `FP16`, `INT8` | `FP16` |

The models are stored in `models/yolo26/<model>/<precision>/` of the models directory, together with a `<model>.labels` file that holds the class names. The models directory is `~/.local/share/openvino_toolkit`, or `$OPENVINO_TOOLKIT_DIR` when the variable is set. Set the variable before the export and before the launch.

`INT8` models are calibrated on the small default dataset of Ultralytics. Check their accuracy before you use them.

### Use another model size or your own model

The sample YAML files use the `n` size in `FP16` precision. For another model, write your own pipeline YAML file and pass it with `yaml_path:=`. Start from a sample file in `/opt/ros/<distro>/share/openvino_node/param/`, for example `pipeline_yolo26_detection.yaml`.

<details>
<summary>Example: inference section for yolo26s on the GPU</summary>

```yaml
infers:
  - name: ObjectDetection
    model: /home/user/.local/share/openvino_toolkit/models/yolo26/yolo26s/FP16/yolo26s.xml
    model_type: yolo26
    engine: GPU
    label: /home/user/.local/share/openvino_toolkit/models/yolo26/yolo26s/FP16/yolo26s.labels
    batch: 1
    confidence_threshold: 0.5
```

</details>

A file that you pass with `yaml_path:=` is given to the node as it is. Write absolute paths and set `engine:` in the file, because `device:=` only changes the sample file.

Each task has its inference name, and every inference needs a `model:` path. Only the first three tasks also need the `model_type` key, because they use inferences of the toolkit that exist for other models too. The other four tasks have their own inference:

| Task | Inference `name` | `model_type` key |
| --- | --- | --- |
| Object detection | `ObjectDetection` | `yolo26` |
| Instance segmentation | `ObjectSegmentationInstance` | `yolo26` |
| Semantic segmentation | `ObjectSegmentation` | `yolo26` |
| Keypoint detection | `KeypointDetection` | Omit the key |
| Oriented bounding boxes | `OrientedObjectDetection` | Omit the key |
| Classification | `ImageClassification` | Omit the key |
| Depth estimation | `DepthEstimation` | Omit the key |

To use a model that you trained yourself, export it with `yolo export model=<file>.pt format=openvino nms=False` and write its class names to a label file, one per line. The detection, segmentation, pose and oriented box pipelines need the output of `nms=False`.

## Use the results in your node

The fields of each result message:

| Message | Fields of each entry of `objects_vector` |
| --- | --- |
| `ObjectsInBoxes` | `object.object_name`, `object.probability`, `roi` |
| `ObjectsInMasks` | `object_name`, `probability`, `roi`, `mask_array` |
| `ObjectsWithKeypoints` | `object`, `roi`, `keypoints`, each with `x`, `y` and `confidence` |
| `ObjectsInOrientedBoxes` | `object`, `center_x`, `center_y`, `width`, `height`, `angle` |
| `Objects` | `object_name`, `probability` |

<details>
<summary>Message definitions for keypoints and oriented boxes</summary>

`ObjectsWithKeypoints`:

```text
std_msgs/Header header                 # timestamp in header is the time the sensor captured the raw data
ObjectWithKeypoints[] objects_vector   # ObjectWithKeypoints array
```

`ObjectWithKeypoints`:

```text
Object object                       # detected object
sensor_msgs/RegionOfInterest roi    # region of interest
Keypoint[] keypoints                # keypoints, in the order defined by the model
```

`Keypoint`:

```text
float32 x           # horizontal position in the image, in pixels
float32 y           # vertical position in the image, in pixels
float32 confidence  # confidence that the keypoint is visible
```

`ObjectsInOrientedBoxes`:

```text
std_msgs/Header header                 # timestamp in header is the time the sensor captured the raw data
ObjectInOrientedBox[] objects_vector   # ObjectInOrientedBox array
```

`ObjectInOrientedBox`:

```text
Object object      # detected object
float32 center_x   # horizontal position of the box center in the image, in pixels
float32 center_y   # vertical position of the box center in the image, in pixels
float32 width      # box size along its own x axis, in pixels
float32 height     # box size along its own y axis, in pixels
float32 angle      # rotation of the box in the image plane, in radians, clockwise
```

</details>

A minimal `rclpy` subscriber for the keypoint detection pipeline:

```python
import rclpy
from rclpy.node import Node

from object_msgs.msg import ObjectsWithKeypoints


class KeypointListener(Node):

    def __init__(self):
        super().__init__('keypoint_listener')
        self.create_subscription(
            ObjectsWithKeypoints, '/ros2_openvino_toolkit/detected_keypoints', self.on_objects, 10)

    def on_objects(self, msg):
        for detected in msg.objects_vector:
            visible = [point for point in detected.keypoints if point.confidence > 0.5]
            self.get_logger().info(
                f'{detected.object.object_name} {detected.object.probability:.2f} '
                f'with {len(visible)} of {len(detected.keypoints)} keypoints visible')


def main():
    rclpy.init()
    rclpy.spin(KeypointListener())


if __name__ == '__main__':
    main()
```

For the other topics, change the message type, the topic and the fields according to the tables above.

## Troubleshooting

| Message or symptom | Cause | Fix |
| --- | --- | --- |
| `WARNING: model not found: <path>` at launch | The model of the task is not exported yet | Run the `setup_models.sh` command that the warning prints, or launch again with `fetch_models:=true` |
| The export fails or stops while it installs packages | No network access or proxy, or less than about 2 GB of free disk space | Set `http_proxy` and `https_proxy`, free disk space, and run the export again |
| The viewer shows no image | No USB camera is connected, or another program uses it | Connect the camera and close other programs that use it |
| `No labels loaded from ...` or `Class id ... is outside the ... labels` | The `label:` file is missing or belongs to another model | Use the `<model>.labels` file that was exported with the model |
| Your own model is rejected at start | It was exported with another output than the pipeline expects | Export it with `nms=False` |
| `ros2 interface show object_msgs/msg/ObjectsWithKeypoints` finds no message | `ros-<distro>-object-msgs` is older than 0.5.0 | Upgrade the package |
| Few or no results for oriented boxes or semantic segmentation | The pretrained models are trained on aerial images and street scenes | Point the camera at such a scene, or use your own model |

## Next steps

- Read the [YOLO26 tutorial of the toolkit](https://github.com/intel/ros2_openvino_toolkit/blob/jazzy/2026.5.0/doc/quick_start/tutorial_for_yolo26.md) for all options.
- Adapt a pipeline: the [YAML configuration guide](https://github.com/intel/ros2_openvino_toolkit/blob/jazzy/2026.5.0/doc/quick_start/yaml_configuration_guide.md) of the toolkit describes inputs, inferences and outputs.
- Compare with the [YOLOv8 node](../../yolo/docs/README.md) of this repository.
- Go back to the [overview of all samples](../../../README.md#samples-at-a-glance).
