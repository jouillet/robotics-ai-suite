#!/usr/bin/env python3
# Copyright (C) 2025 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

import ctypes
import logging
import os
from pathlib import Path
import subprocess
import sys
from tempfile import NamedTemporaryFile

from ament_index_python.packages import (
    get_package_prefix,
    get_package_share_directory,
    PackageNotFoundError,
)
from launch import LaunchDescription
from launch.actions import (
    DeclareLaunchArgument,
    ExecuteProcess,
    IncludeLaunchDescription,
    LogInfo,
    OpaqueFunction,
    SetEnvironmentVariable,
    Shutdown,
)
from launch.launch_description_sources import PythonLaunchDescriptionSource
from launch_ros.actions import Node
import yaml

logging.basicConfig(level=logging.INFO)
logger = logging.getLogger(__name__)
ROS_DISTRO_VERSION = os.environ.get('ROS_DISTRO', 'humble')  # Default to 'humble' if not set
HEADLESS_CHOICES = ('auto', 'true', 'false')
VIEWER_CHOICES = ('rqt', 'rviz2', 'none')
VIEWER_PACKAGES = {'rqt': 'rqt_image_view', 'rviz2': 'rviz2'}
# device:=AUTO (the default): OpenVINO uses the GPU, and the CPU when no GPU is available.
AUTO_ENGINE = 'AUTO:GPU,CPU'
MODELS_PLACEHOLDER = '<OPENVINO_NODE_SHARE>'
SEGMENTATION_TOPIC = '/ros2_openvino_toolkit/segmented_objects'
IMAGE_TOPIC = '/ros2_openvino_toolkit/image_rviz'


def display_available():
    """Return True if a Wayland or X11 display can be used for GUI windows."""
    if os.environ.get('WAYLAND_DISPLAY'):
        return True
    display = os.environ.get('DISPLAY')
    if not display:
        return False
    try:
        x11 = ctypes.CDLL('libX11.so.6')
    except OSError:
        return True  # libX11 is missing, so the display cannot be checked: trust DISPLAY
    x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
    x11.XOpenDisplay.restype = ctypes.c_void_p
    handle = x11.XOpenDisplay(display.encode())
    if not handle:
        return False
    x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
    x11.XCloseDisplay(handle)
    return True


def resolve_headless(choice, has_display):
    """Return (headless, error) for the headless launch argument."""
    choice = choice.lower()
    if choice not in HEADLESS_CHOICES:
        choices = ', '.join(HEADLESS_CHOICES)
        return None, f"Invalid headless value '{choice}'. Use one of: {choices}"
    if choice == 'auto':
        return not has_display, None
    if choice == 'false' and not has_display:
        return None, (
            'headless:=false, but no display is available (DISPLAY and WAYLAND_DISPLAY are unset '
            'or cannot be opened), so the viewer cannot start. Use headless:=auto or '
            'headless:=true.'
        )
    return choice == 'true', None


def resolve_viewer(choice):
    """Return (viewer, error) for the viewer launch argument."""
    choice = choice.lower()
    if choice not in VIEWER_CHOICES:
        choices = ', '.join(VIEWER_CHOICES)
        return None, f"Invalid viewer value '{choice}'. Use one of: {choices}"
    return choice, None


def viewer_error(viewer):
    """Return an error message if the package of the viewer is not installed, or None."""
    package = VIEWER_PACKAGES.get(viewer)
    if package is None:
        return None
    try:
        get_package_prefix(package)
    except PackageNotFoundError:
        debian_package = f"ros-{ROS_DISTRO_VERSION}-{package.replace('_', '-')}"
        return (
            f'viewer:={viewer} needs {debian_package}, which is not installed. '
            'Install it or use viewer:=none.'
        )
    return None


def remove_rviz_output(pipeline):
    """Drop the RViz output, which opens a GUI window, from a pipeline config."""
    pipeline['outputs'] = [output for output in pipeline['outputs'] if output != 'RViz']
    for connection in pipeline.get('connects', []):
        connection['right'] = [target for target in connection['right'] if target != 'RViz']


def openvino_devices():
    """Return the devices OpenVINO can use, or None if they cannot be listed."""
    # Importing openvino loads its telemetry, whose sender can block when there is no internet
    # access; without the module, OpenVINO falls back to a no-op stub.
    sys.modules.setdefault('openvino_telemetry', None)
    try:
        import openvino
    except ImportError:
        return None
    return list(openvino.Core().available_devices)


def device_error(device, available, supported):
    """Return an error message if the device cannot be used, or None if it can."""
    if available is None:
        return None

    def present(name):
        return any(dev == name or dev.startswith(name + '.') for dev in available)

    usable = [dev for dev in supported if dev != 'AUTO' and present(dev)]
    if device in usable or (device == 'AUTO' and (present('GPU') or present('CPU'))):
        return None
    return (
        f"Device '{device}' is not available on this system. OpenVINO devices: "
        f"{', '.join(available) or 'none'}. Use device:=AUTO or one of: {', '.join(usable)}."
    )


def inference_engine(device):
    """Return the OpenVINO device string for the device launch argument."""
    return AUTO_ENGINE if device == 'AUTO' else device


def toolkit_dir():
    """Return the directory that holds the models, in the lookup order of openvino_node."""
    env_dir = os.environ.get('OPENVINO_TOOLKIT_DIR')
    if env_dir:
        return os.path.abspath(os.path.expanduser(env_dir))
    data_home = os.environ.get('XDG_DATA_HOME') or os.path.join(
        os.path.expanduser('~'), '.local', 'share'
    )
    user_dir = os.path.join(data_home, 'openvino_toolkit')
    for candidate in (user_dir, '/opt/openvino_toolkit'):
        if os.path.isdir(os.path.join(candidate, 'models')):
            return candidate
    return user_dir


def setup_models_script():
    """Return setup_models.sh of openvino_node, or None with a toolkit older than 1.1.0."""
    lib_dir = Path(get_package_prefix('openvino_node')) / 'lib' / 'openvino_node'
    script = lib_dir / 'setup_models.sh'
    return script if script.is_file() else None


def fetch_model(script, model, toolkit):
    """Get a model with setup_models.sh and return True if its file exists afterwards."""
    env = dict(os.environ, OPENVINO_TOOLKIT_DIR=toolkit)
    subprocess.run([str(script), '--model', model], env=env, check=False)
    return os.path.isfile(model)


def create_modified_yaml(device, toolkit, headless=False):
    """Write the pipeline config of this run and return (config path, model path)."""
    try:
        template_path = (
            Path(get_package_share_directory('segmentation_realsense_tutorial'))
            / 'param'
            / 'object_segmentation_pipeline.yaml'
        )

        # Get package share directory for dynamic path resolution
        package_share_dir = get_package_share_directory('segmentation_realsense_tutorial')

        with template_path.open('r') as file:
            config = yaml.safe_load(file)

        # Update paths dynamically using ROS package share directory
        pipeline = config['Pipelines'][0]
        infer = pipeline['infers'][0]
        infer['model'] = infer['model'].replace(MODELS_PLACEHOLDER, toolkit)
        infer['label'] = os.path.join(package_share_dir, 'label', 'object.labels')
        infer['engine'] = inference_engine(device)
        if headless:
            remove_rviz_output(pipeline)

        with NamedTemporaryFile(mode='w', delete=False, suffix='.yaml') as tmp_file:
            yaml.safe_dump(config, tmp_file)
        return tmp_file.name, infer['model']
    except FileNotFoundError as e:
        logger.error(f'Configuration file not found: {e}')
        sys.exit(1)

    except yaml.YAMLError as e:
        logger.error(f'Error parsing YAML file: {e}')
        sys.exit(1)


def generate_launch_description(*args, **kwargs):
    supported_devices = ['GPU', 'CPU', 'AUTO']

    ld_preload_action = None
    if ROS_DISTRO_VERSION == 'jazzy':
        ld_preload_action = SetEnvironmentVariable(
            name='LD_PRELOAD',
            value=(
                f'/opt/ros/{ROS_DISTRO_VERSION}/lib/libfastcdr.so:'
                f'/opt/ros/{ROS_DISTRO_VERSION}/lib/libfastrtps.so'
            ),
        )

    def launch_nodes(context, *args, **kwargs):
        selected_device = context.launch_configurations['device']

        # Check if the provided device is supported
        if selected_device not in supported_devices:
            logger.error(
                f"Error: Unsupported device \
                         '{selected_device}'. Supported devices are: \
                            {supported_devices}"
            )
            return [Shutdown(reason=f"Unsupported device '{selected_device}'")]

        available = openvino_devices()
        if available is None:
            logger.warning('Could not list OpenVINO devices; starting without a device check.')
        error = device_error(selected_device, available, supported_devices)
        if error:
            logger.error(error)
            return [Shutdown(reason=error)]

        headless, error = resolve_headless(
            context.launch_configurations['headless'], display_available()
        )
        if error:
            logger.error(error)
            return [Shutdown(reason=error)]

        viewer, error = resolve_viewer(context.launch_configurations['viewer'])
        if not error and not headless:
            error = viewer_error(viewer)
        if error:
            logger.error(error)
            return [Shutdown(reason=error)]

        script = setup_models_script()
        if script is None:
            error = (
                'openvino_node has no setup_models.sh. This tutorial needs the ROS 2 OpenVINO '
                f'toolkit 2026.5.0 or later: upgrade ros-{ROS_DISTRO_VERSION}-openvino-node.'
            )
            logger.error(error)
            return [Shutdown(reason=error)]

        toolkit = toolkit_dir()
        modified_config_path, model = create_modified_yaml(selected_device, toolkit, headless)
        if not os.path.isfile(model):
            logger.info(f'Model not found: {model}. Fetching it, which can take a few minutes.')
            if not fetch_model(script, model, toolkit):
                error = (
                    f'Could not get the model {model}. Check the network access and run: '
                    f'OPENVINO_TOOLKIT_DIR={toolkit} ros2 run openvino_node setup_models.sh '
                    f'--model {model}'
                )
                logger.error(error)
                return [Shutdown(reason=error)]
        device_log = LogInfo(
            msg=f'{selected_device} device selected for inference '
            f'(OpenVINO device: {inference_engine(selected_device)})'
        )

        realsense_launch = IncludeLaunchDescription(
            PythonLaunchDescriptionSource(
                [
                    os.path.join(
                        get_package_share_directory('realsense2_camera'), 'launch', 'rs_launch.py'
                    )
                ]
            ),
            launch_arguments={
                'enable_infra1': 'true',
                'align_depth.enable': 'true',
                'enable_sync': 'true',
                'initial_reset': 'true',
                'pointcloud.enable': 'true',
                'camera_namespace': '/',
            }.items(),
        )
        viewer_actions = []
        if viewer == 'rqt':
            viewer_actions.append(
                ExecuteProcess(
                    cmd=['rqt', '--standalone', 'rqt_image_view', '--args', IMAGE_TOPIC],
                    output='screen',
                )
            )
        elif viewer == 'rviz2':
            default_rviz = os.path.join(
                get_package_share_directory('segmentation_realsense_tutorial'),
                'rviz',
                'default.rviz',
            )
            viewer_actions.append(
                Node(
                    package='rviz2',
                    executable='rviz2',
                    output='screen',
                    arguments=['--display-config', default_rviz],
                )
            )

        openvino_node = Node(
            package='openvino_node',
            executable='pipeline_with_params',
            name='segmentation_pipeline',
            arguments=['-config', modified_config_path],
            remappings=[
                ('/openvino_toolkit/image_raw', '/camera/color/image_raw'),
                (
                    '/openvino_toolkit/segmentation/segmented_objects',
                    '/ros2_openvino_toolkit/segmented_objects',
                ),
                ('/openvino_toolkit/segmentation/images', IMAGE_TOPIC),
            ],
            output='screen',
            on_exit=Shutdown(reason='openvino_node exited'),
        )

        if headless:
            return [
                device_log,
                LogInfo(
                    msg=(
                        'Headless mode: no viewer is started. To see the results, run: '
                        f'ros2 topic echo {SEGMENTATION_TOPIC} | grep -E "object_name|probability"'
                    )
                ),
                openvino_node,
                realsense_launch,
            ]
        return [device_log, openvino_node, *viewer_actions, realsense_launch]

    return LaunchDescription(
        [
            DeclareLaunchArgument(
                'device',
                default_value='AUTO',
                description=(
                    'Inference device: AUTO (GPU if available, otherwise CPU), GPU, or CPU'
                ),
            ),
            DeclareLaunchArgument(
                'headless',
                default_value='auto',
                description=(
                    'Run without a viewer: auto (when no display is available), true, or false'
                ),
            ),
            DeclareLaunchArgument(
                'viewer',
                default_value='rqt',
                description='Viewer for the annotated image: rqt, rviz2, or none',
            ),
            *([ld_preload_action] if ld_preload_action else []),
            OpaqueFunction(function=launch_nodes),
        ]
    )


if __name__ == '__main__':
    ld = generate_launch_description()
