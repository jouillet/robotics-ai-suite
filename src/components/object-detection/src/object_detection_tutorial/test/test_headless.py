# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

import ctypes
import importlib.util
from pathlib import Path

import pytest
import yaml

PACKAGE_DIR = Path(__file__).resolve().parents[1]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


launch = load('od_launch', PACKAGE_DIR / 'launch' / 'openvino_object_detection.launch.py')
printer = load('print_detections', PACKAGE_DIR / 'scripts' / 'print_detections.py')


def pipeline_config():
    with (PACKAGE_DIR / 'param' / 'object_detection_pipeline.yaml').open() as file:
        return yaml.safe_load(file)['Pipelines'][0]


def test_remove_rviz_output():
    pipeline = pipeline_config()
    assert 'RViz' in pipeline['outputs']
    launch.remove_rviz_output(pipeline)
    assert pipeline['outputs'] == ['RosTopic']
    assert all('RViz' not in connection['right'] for connection in pipeline['connects'])
    assert {'left': 'Image', 'right': ['ObjectDetection']} in pipeline['connects']


@pytest.mark.parametrize('choice, has_display, headless', [
    ('auto', False, True),
    ('auto', True, False),
    ('AUTO', False, True),
    ('true', True, True),
    ('true', False, True),
    ('false', True, False),
])
def test_resolve_headless(choice, has_display, headless):
    assert launch.resolve_headless(choice, has_display) == (headless, None)


@pytest.mark.parametrize('choice, has_display, message', [
    ('false', False, 'no display is available'),
    ('maybe', True, 'Invalid headless value'),
])
def test_resolve_headless_errors(choice, has_display, message):
    headless, error = launch.resolve_headless(choice, has_display)
    assert headless is None
    assert message in error


@pytest.mark.parametrize('choice, viewer', [
    ('rqt', 'rqt'),
    ('RViz2', 'rviz2'),
    ('none', 'none'),
])
def test_resolve_viewer(choice, viewer):
    assert launch.resolve_viewer(choice) == (viewer, None)


def test_resolve_viewer_error():
    viewer, error = launch.resolve_viewer('gazebo')
    assert viewer is None
    assert 'Invalid viewer value' in error


def test_viewer_error(monkeypatch):
    monkeypatch.setattr(launch, 'get_package_prefix', lambda package: '/opt/ros')
    assert launch.viewer_error('rqt') is None

    def not_installed(package):
        raise launch.PackageNotFoundError(package)

    monkeypatch.setattr(launch, 'get_package_prefix', not_installed)
    assert launch.viewer_error('none') is None
    assert f'ros-{launch.ROS_DISTRO_VERSION}-rqt-image-view' in launch.viewer_error('rqt')
    assert f'ros-{launch.ROS_DISTRO_VERSION}-rviz2' in launch.viewer_error('rviz2')


def test_display_available_without_display(monkeypatch):
    monkeypatch.delenv('DISPLAY', raising=False)
    monkeypatch.delenv('WAYLAND_DISPLAY', raising=False)
    assert launch.display_available() is False


def test_display_available_with_wayland(monkeypatch):
    monkeypatch.delenv('DISPLAY', raising=False)
    monkeypatch.setenv('WAYLAND_DISPLAY', 'wayland-0')
    assert launch.display_available() is True


def test_display_available_with_unreachable_x_display(monkeypatch):
    try:
        ctypes.CDLL('libX11.so.6')
    except OSError:
        pytest.skip('libX11 is not installed')
    monkeypatch.delenv('WAYLAND_DISPLAY', raising=False)
    monkeypatch.setenv('DISPLAY', ':4242')
    assert launch.display_available() is False


def test_summarize():
    objects = [('car', 0.84), ('bicycle', 0.66), ('parking', 0.75)]
    assert printer.summarize(objects) == 'car 0.84, parking 0.75, bicycle 0.66'
    assert printer.summarize([]) == 'no objects'
    assert printer.summarize(objects, limit=2) == 'car 0.84, parking 0.75, ... (3 objects)'


def test_launch_argument_defaults():
    description = launch.generate_launch_description()
    arguments = {arg.name: arg for arg in description.get_launch_arguments()}
    assert set(arguments) >= {'device', 'headless', 'viewer'}
    assert [part.text for part in arguments['device'].default_value] == ['AUTO']
    assert [part.text for part in arguments['headless'].default_value] == ['auto']
    assert [part.text for part in arguments['viewer'].default_value] == ['rqt']


@pytest.mark.parametrize('device, available, engine', [
    ('AUTO', ['CPU', 'GPU'], 'GPU'),
    ('AUTO', ['CPU', 'GPU.0', 'GPU.1', 'NPU'], 'GPU'),
    ('AUTO', ['CPU', 'NPU'], 'NPU'),
    ('AUTO', ['CPU'], 'CPU'),
    ('AUTO', None, 'AUTO:GPU,CPU'),
    ('NPU', ['CPU', 'NPU'], 'NPU'),
    ('GPU', None, 'GPU'),
])
def test_inference_engine(device, available, engine):
    assert launch.inference_engine(device, available) == engine


@pytest.mark.parametrize('device, available', [
    ('AUTO', ['CPU']),
    ('AUTO', ['NPU']),
    ('AUTO', ['CPU', 'GPU']),
    ('GPU', ['CPU', 'GPU']),
    ('GPU', ['CPU', 'GPU.0', 'GPU.1']),
    ('NPU', ['CPU', 'NPU']),
    ('CPU', ['CPU']),
    ('GPU', None),
])
def test_device_usable(device, available):
    assert launch.device_error(device, available, ['NPU', 'GPU', 'CPU', 'AUTO']) is None


def test_device_not_available_lists_devices():
    error = launch.device_error('GPU', ['CPU', 'NPU'], ['NPU', 'GPU', 'CPU', 'AUTO'])
    assert "Device 'GPU' is not available" in error
    assert 'OpenVINO devices: CPU, NPU.' in error
    assert 'Use device:=AUTO or one of: NPU, CPU.' in error


def test_openvino_devices():
    devices = launch.openvino_devices()
    assert devices is None or 'CPU' in devices


def test_toolkit_dir_from_environment(monkeypatch, tmp_path):
    monkeypatch.setenv('OPENVINO_TOOLKIT_DIR', str(tmp_path))
    assert launch.toolkit_dir() == str(tmp_path)


def test_toolkit_dir_with_user_models(monkeypatch, tmp_path):
    monkeypatch.delenv('OPENVINO_TOOLKIT_DIR', raising=False)
    monkeypatch.setenv('XDG_DATA_HOME', str(tmp_path))
    (tmp_path / 'openvino_toolkit' / 'models').mkdir(parents=True)
    assert launch.toolkit_dir() == str(tmp_path / 'openvino_toolkit')


@pytest.mark.parametrize('system_models', [True, False])
def test_toolkit_dir_without_user_models(monkeypatch, tmp_path, system_models):
    monkeypatch.delenv('OPENVINO_TOOLKIT_DIR', raising=False)
    monkeypatch.setenv('XDG_DATA_HOME', str(tmp_path))
    with monkeypatch.context() as patch:
        patch.setattr(
            launch.os.path, 'isdir', lambda path: system_models and path.startswith('/opt/')
        )
        toolkit = launch.toolkit_dir()
    expected = '/opt/openvino_toolkit' if system_models else str(tmp_path / 'openvino_toolkit')
    assert toolkit == expected


def test_model_path_uses_models_placeholder():
    model = pipeline_config()['infers'][0]['model']
    assert model.startswith(launch.MODELS_PLACEHOLDER + '/models/')


@pytest.mark.parametrize('command, fetched', [
    ('test "$1" = --model && touch "$OPENVINO_TOOLKIT_DIR/model.xml"', True),
    ('exit 1', False),
])
def test_fetch_model(tmp_path, command, fetched):
    script = tmp_path / 'setup_models.sh'
    script.write_text(f'#!/bin/sh\n{command}\n')
    script.chmod(0o755)
    model = tmp_path / 'model.xml'
    assert launch.fetch_model(script, str(model), str(tmp_path)) is fetched
