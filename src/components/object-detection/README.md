<!--
Copyright (C) 2025 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

# OpenVINO Vision Applications

ROS 2 perception samples that run on Intel® CPUs, GPUs and NPUs with OpenVINO™: object detection, semantic segmentation, YOLOv8 and YOLO26. Each sample installs as a Debian package for ROS 2 Humble, Jazzy and Lyrical, and publishes its results on ROS topics that your own nodes can use.

- **New here?** Start with the [quick start](#quick-start).
- **Looking for a sample?** See [Samples at a glance](#samples-at-a-glance).
- **Working on this repository?** Go to the [developer guide](#developer-guide).

## Samples at a glance

| Sample | What it does | Input | Devices | Guide |
| --- | --- | --- | --- | --- |
| Object detection | Detects COCO objects with `ssdlite_mobilenet_v2` | Bundled image | CPU, GPU, NPU | [Object detection tutorial](src/object_detection_tutorial/docs/README.md) |
| Segmentation | Labels each pixel with `deeplabv3` | Intel® RealSense™ camera | CPU, GPU | [Segmentation tutorial](src/segmentation_realsense_tutorial/docs/README.md) |
| YOLOv8 | Detection, segmentation and pose in a dedicated node | Any ROS image topics, RGB or RGB-D | CPU, GPU | [YOLOv8 tutorial](src/yolo/docs/README.md) |
| YOLO26 | Detection, instance and semantic segmentation, pose, oriented boxes, classification and depth | USB camera | CPU by default, any OpenVINO device with `device:=` | [YOLO26 tutorial](src/yolo26/docs/README.md) |

How to install and run each sample, and where its results arrive:

| Sample | Debian package | Run | Main result topic |
| --- | --- | --- | --- |
| Object detection | `ros-<distro>-object-detection-tutorial` | `ros2 launch object_detection_tutorial openvino_object_detection.launch.py` | `/ros2_openvino_toolkit/detected_objects` (`object_msgs/msg/ObjectsInBoxes`) |
| Segmentation | `ros-<distro>-segmentation-realsense-tutorial` | `ros2 launch segmentation_realsense_tutorial openvino_segmentation.launch.py` | `/ros2_openvino_toolkit/segmented_objects` (`object_msgs/msg/ObjectsInMasks`) |
| YOLOv8 | `ros-<distro>-openvino-yolov8` | `ros2 run yolo yolo --toml pipeline.toml` | `/<pipeline>/<image topic>/yolo_frame` (`yolo_msgs/msg/YoloFrame`) |
| YOLO26 | `ros-<distro>-openvino-yolo26` | `ros2 launch openvino_node pipeline_yolo26_detection.launch.py` | `/ros2_openvino_toolkit/detected_objects` (`object_msgs/msg/ObjectsInBoxes`), and one topic for each other task |

Replace `<distro>` with `humble`, `jazzy` or `lyrical`. If you are unsure which YOLO sample fits, see [YOLOv8 or YOLO26](src/yolo/docs/README.md#yolov8-or-yolo26).

The platform documentation is published in the [developer guide](https://developer.robotics.intel.com/development-stack/ai_resources/openvino/reference_applications/), with a page for each of these tutorials:

- [Object detection](https://developer.robotics.intel.com/development-stack/ai_resources/openvino/reference_applications/object_detection_tutorial/)
- [Segmentation](https://developer.robotics.intel.com/development-stack/ai_resources/openvino/reference_applications/segmentation_realsense_tutorial/)
- [YOLOv8](https://developer.robotics.intel.com/development-stack/ai_resources/openvino/reference_applications/yolov8_openvino_tutorial/)

## How the samples fit together

The object detection, segmentation and YOLO26 samples run pipelines of the [ROS 2 OpenVINO toolkit](https://github.com/intel/ros2_openvino_toolkit) (`openvino_node`). The YOLOv8 sample is a node of this repository.

```mermaid
flowchart LR
    image["Bundled image"] --> od
    realsense["RealSense camera"] --> seg
    usb["USB camera"] --> y26
    topics["ROS image topics"] --> y8

    subgraph toolkit["openvino_node, ROS 2 OpenVINO toolkit"]
        od["Object detection pipeline"]
        seg["Segmentation pipeline"]
        y26["YOLO26 pipelines"]
    end
    y8["YOLOv8 node"]

    od --> results["Result topics"]
    seg --> results
    y26 --> results
    y8 --> results
    od --> annotated["Annotated image topics"]
    seg --> annotated
    y26 --> annotated
    y8 --> annotated

    results --> app["Your node"]
    annotated --> viewer["RViz or rqt_image_view"]
```

The Debian packages depend on each other as follows. All names start with `ros-<distro>-`, and the packages with a thick border are built from this repository.

```mermaid
flowchart TD
    odt["object-detection-tutorial"] --> node
    odt --> msgs
    seg["segmentation-realsense-tutorial"] --> node
    seg --> rs["realsense2-camera"]
    y26["openvino-yolo26"] --> node
    y26 --> msgs
    node["openvino-node, 2026.5.0 or later"] --> msgs["object-msgs, 0.5.0 or later"]
    y8["openvino-yolov8"] --> y8m["openvino-yolov8-msgs"]

    classDef here stroke-width:3px
    class odt,seg,y26,y8,y8m here
```

## Quick start

The object detection tutorial is the fastest way to see a result, because it needs no camera.

1. Prepare the system as described in [Getting started](https://developer.robotics.intel.com/development-stack/platform_foundation/getting_started/). Your APT sources must provide the ROS 2 OpenVINO toolkit 2026.5.0 or later, see [Compatibility](#compatibility).
2. Source ROS 2 and install the tutorial:

   ```bash
   source /opt/ros/jazzy/setup.bash   # or humble, lyrical
   sudo apt install ros-${ROS_DISTRO}-object-detection-tutorial
   ```

3. Launch it:

   ```bash
   ros2 launch object_detection_tutorial openvino_object_detection.launch.py
   ```

The first launch fetches and converts the model, which needs network access and takes a few minutes. After that, `rqt_image_view` shows the image with a box and a label for each detected object. On a system without a display, the detections are printed in the terminal instead.

From here, pick `device:=NPU`, read the results from your own node, or try another sample: each [guide](#samples-at-a-glance) shows how.

## Compatibility

| ROS 2 distribution | Ubuntu | ROS 2 OpenVINO toolkit | OpenVINO used by the toolkit |
| --- | --- | --- | --- |
| Humble | 22.04 | 2026.5.0 or later (`humble/2026.5.0`) | 2026.5.0 |
| Jazzy | 24.04 | 2026.5.0 or later (`jazzy/2026.5.0`) | 2026.5.0 |
| Lyrical | 26.04 | 2026.5.0 or later (`lyrical/2026.5.0`) | 2026.5.0 |

The OpenVINO releases are those of the [ROS 2 OpenVINO toolkit](https://github.com/intel/ros2_openvino_toolkit#ros2-version-supported), which provides `openvino_node`. From 2026.5.0 on, the version of the toolkit packages follows the OpenVINO release they are built with, for example `ros-jazzy-openvino-node` `2026.5.0-1`. The packages of this repository keep their own version.

- The object detection, segmentation and YOLO26 packages depend on `ros-<distro>-openvino-node (>= 2026.5.0)`.
- The object messages come from the toolkit: `ros-<distro>-object-msgs`, 0.5.0 or later. This repository no longer builds that package.
- The YOLOv8 package does not use the toolkit. It is built with the OpenVINO release of the table and depends on the runtime packages of that release, for example `openvino-libraries-2026.5.0`, from the Intel OpenVINO APT repository. These packages can be installed next to another OpenVINO release.

> [!IMPORTANT]
> If you upgrade from an earlier release of these samples, also upgrade the toolkit to 2026.5.0. With a toolkit older than 1.1.0, the object detection and segmentation tutorials stop at launch and tell you to upgrade `ros-<distro>-openvino-node`.
> The segmentation results moved from `/ros2_openvino_toolkit/segmented_obejcts` to `/ros2_openvino_toolkit/segmented_objects`.

## Models

No model is part of the Debian packages. Each sample gets its model on your machine:

| Sample | Model | How you get it |
| --- | --- | --- |
| Object detection | `ssdlite_mobilenet_v2`, TensorFlow, COCO | Fetched and converted on the first launch |
| Segmentation | `deeplabv3`, TensorFlow, Pascal VOC | Fetched and converted on the first launch |
| YOLO26 | `yolo26n` and its task variants, Ultralytics | `ros2 run openvino_node setup_models.sh --sample pipeline_yolo26_<task>`, or `fetch_models:=true` at launch |
| YOLOv8 | `yolov8` in the configured size and task, Ultralytics | Downloaded and converted by the node at start, into `models/` of the working directory |

The object detection, segmentation and YOLO26 samples share one models directory. It is the first of these that applies:

1. `$OPENVINO_TOOLKIT_DIR`, when the variable is set.
2. `~/.local/share/openvino_toolkit`, when it contains a `models` folder. `XDG_DATA_HOME` replaces `~/.local/share` when it is set.
3. `/opt/openvino_toolkit`, when it contains a `models` folder.
4. `~/.local/share/openvino_toolkit` otherwise. New models are stored there.

To prepare a machine that has no network access, fetch the models on a connected machine and copy the directory:

```bash
ros2 run openvino_node setup_models.sh --sample pipeline_object --sample pipeline_segmentation
```

`pipeline_object` and `pipeline_segmentation` are the toolkit samples that use the models of the two tutorials.

> [!NOTE]
> The YOLOv8 and YOLO26 code and weights are provided by Ultralytics under its own terms, see the [Ultralytics license](https://www.ultralytics.com/license). They are downloaded on your machine and are not part of this repository or its Debian packages.

## Choose the inference device

| Sample | How to select | Values | Default |
| --- | --- | --- | --- |
| Object detection | `device:=` launch argument | `AUTO`, `GPU`, `NPU`, `CPU` | `AUTO`: the GPU, then the NPU, then the CPU |
| Segmentation | `device:=` launch argument | `AUTO`, `GPU`, `CPU` | `AUTO`: the GPU, then the CPU |
| YOLO26 | `device:=` launch argument | Any OpenVINO device, for example `CPU`, `GPU`, `NPU` | `CPU` |
| YOLOv8 | `device` key in `pipeline.toml` | `CPU`, `GPU` | Set in the file |

The two tutorials check the device before they start. If it is not available, they stop and list the devices that OpenVINO can use.

## Troubleshooting

| Symptom | Cause | Fix |
| --- | --- | --- |
| `openvino_node has no setup_models.sh` at launch | The installed toolkit is older than 1.1.0 | Check `apt policy ros-<distro>-openvino-node` and upgrade the package to 2026.5.0 or later |
| `Could not get the model ...` at launch | No network access or proxy during the first launch, or the models directory is not writable | Set `http_proxy` and `https_proxy`, then run the `setup_models.sh` command that the message prints. Or set `OPENVINO_TOOLKIT_DIR` to a directory that holds the models |
| `Device 'NPU' is not available on this system` | OpenVINO does not list the device, usually because its driver is missing | Install the driver, see the prerequisites of the sample, or use `device:=AUTO` |
| `headless:=false, but no display is available` | No X11 or Wayland display can be opened | Use `headless:=auto` or `headless:=true` |
| Nothing arrives on `/ros2_openvino_toolkit/segmented_obejcts` | The topic is now `/ros2_openvino_toolkit/segmented_objects` | Update the subscriber |
| YOLO26 launch prints `WARNING: model not found` | The model is not exported yet | Launch again with `fetch_models:=true`, or run the `setup_models.sh` command that the warning prints |

Each sample guide has a troubleshooting section for its own messages.

## Developer guide

### Repository layout

<details>
<summary>Directories and what they contain</summary>

```text
.
├── CMakeLists.txt            # Top-level project with the package and debian-build-deps targets
├── Makefile                  # Entry point for build, test, lint and packaging
├── robotics-project.json     # The packages that are built and released
├── cmake/                    # Debian packaging helpers for CPack
├── ci/                       # CI requirements and OneBOM registration
├── workshop/                 # Workshop definition for the object detection tutorial
└── src/
    ├── object_detection_tutorial/        # Launch file, pipeline YAML, labels, image, tests
    ├── segmentation_realsense_tutorial/  # Launch file, pipeline YAML, labels, tests
    ├── yolo/                             # YOLOv8 C++ node
    ├── yolo_msgs/                        # Messages of the YOLOv8 node
    └── yolo26/                           # Metapackage for the YOLO26 pipelines of openvino_node
```

</details>

### Build the Debian packages

Packages are built natively with CMake and CPack. Set `ROS_DISTRO` to `humble` (Ubuntu 22.04), `jazzy` (Ubuntu 24.04) or `lyrical` (Ubuntu 26.04) and run `make package`. The packages are written to `build/debian-packages/packages/`.

```bash
ROS_DISTRO=jazzy make package
```

The build reads the build dependencies of each package from its `CMakeLists.txt`. To install them first, for example in a fresh container, run:

```bash
ROS_DISTRO=jazzy make install-debian-build-deps
```

To do both inside a ROS container on the host:

```bash
ROS_DISTRO=jazzy make container-package
```

List the built packages:

```bash
ls build/debian-packages/packages/*.deb
```

```text
ros-jazzy-object-detection-tutorial_2.3-9_amd64.deb
ros-jazzy-openvino-yolo26_2.3-2_amd64.deb
ros-jazzy-openvino-yolov8-msgs_2.3-3_amd64.deb
ros-jazzy-openvino-yolov8_2.3-7_amd64.deb
ros-jazzy-segmentation-realsense-tutorial_2.3-9_amd64.deb
```

To remove all build artifacts, run `make clean`.

### Install the built packages

```bash
source /opt/ros/jazzy/setup.bash
sudo apt update
sudo apt install ./build/debian-packages/packages/*.deb
```

APT must be able to find the ROS 2 OpenVINO toolkit 2026.5.0 or later. If your APT sources do not provide it, each `<distro>/2026.5.0` [release of the toolkit](https://github.com/intel/ros2_openvino_toolkit/releases) has the packages as `ros-<distro>-openvino-toolkit_2026.5.0_amd64.tar.gz`: extract the archive and install its `.deb` files in the same `apt install` command.

### Test

Build the packages and run their tests with `colcon`:

```bash
ROS_DISTRO=jazzy make test
```

Or inside a ROS container on the host:

```bash
ROS_DISTRO=jazzy make container-test
```

### Lint and license checks

```bash
make lint
make license-check
```

### Add a package

1. Create `src/<name>/` with a `package.xml` and a `CMakeLists.txt`.
2. End the `CMakeLists.txt` with `configure_ros_debian_package_with_metadata(...)` from [cmake/RosDebianPackage.cmake](cmake/RosDebianPackage.cmake). Copy the block of an existing package and keep one quoted dependency per line, because the build dependencies are read from the file line by line.
3. Add `src/<name>/<distro>/debian/changelog` for `humble`, `jazzy` and `lyrical`. The top entry sets the version of the Debian package.
4. Register the package in [robotics-project.json](robotics-project.json), in `changelog_components` and in `package_components`. Packages are built in the listed order, so place it after the packages that it needs at build time.
5. Add `src/<name>/docs/README.md` with the sections of the existing guides, and a row in the tables of this page.
6. Add the Debian packages to [ci/OneBOM/ComponentRegister.json](ci/OneBOM/ComponentRegister.json) and [ci/OneBOM/ElementsComponent.json](ci/OneBOM/ElementsComponent.json).
7. Run `make container-package`, `make container-test`, `make lint` and `make license-check`.

### Makefile targets

Run `make` without a target to list them.

<details>
<summary>All targets</summary>

```text
Target                   Description
------                   -----------
build                    Build selected ROS packages with Colcon for local development
clean                    Remove local build, install, log, and package artifacts
container-package        Build Debian packages inside a ROS container on the host
container-test           Build & test with Colcon inside a ROS container on the host
debian-build-deps        Generate Debian Build-Depends control files without configuring components
install-debian-build-deps Install generated Debian Build-Depends with APT
license-check            Perform a REUSE license check using docker container https://hub.docker.com/r/fsfe/reuse
lint                     Run all sub-linters using super-linter (using linters defined for this repo only)
lint-all                 Run super-linter over entire repository (auto-detects code to lint)
lint-bash                Run Bash linter using super-linter
lint-clang               Run clang-format linter using super-linter
lint-python              Run Python linters (pylint, flake8) using super-linter
package                  Build native Debian packages using CMake + CPack
source-package           Create source package tarball
test                     Build & test with Colcon
```

</details>

## License

OpenVINO Vision Applications is licensed under [Apache 2.0 License](./LICENSES/Apache-2.0.txt).
