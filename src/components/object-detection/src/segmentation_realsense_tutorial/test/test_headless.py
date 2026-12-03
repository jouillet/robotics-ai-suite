# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

import importlib.util
from pathlib import Path

import pytest
import yaml

PACKAGE_DIR = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location(
    'seg_launch', PACKAGE_DIR / 'launch' / 'openvino_segmentation.launch.py'
)
launch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(launch)


def test_remove_rviz_output():
    with (PACKAGE_DIR / 'param' / 'object_segmentation_pipeline.yaml').open() as file:
        pipeline = yaml.safe_load(file)['Pipelines'][0]
    assert 'RViz' in pipeline['outputs']
    launch.remove_rviz_output(pipeline)
    assert pipeline['outputs'] == ['RosTopic']
    assert all('RViz' not in connection['right'] for connection in pipeline['connects'])
    camera_to_model = {'left': 'RealSenseCameraTopic', 'right': ['ObjectSegmentation']}
    assert camera_to_model in pipeline['connects']


@pytest.mark.parametrize('choice, has_display, expected', [
    ('auto', False, (True, None)),
    ('auto', True, (False, None)),
    ('true', True, (True, None)),
    ('false', True, (False, None)),
])
def test_resolve_headless(choice, has_display, expected):
    assert launch.resolve_headless(choice, has_display) == expected


def test_resolve_headless_false_without_display():
    headless, error = launch.resolve_headless('false', False)
    assert headless is None
    assert 'no display is available' in error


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


def test_launch_argument_defaults():
    description = launch.generate_launch_description()
    arguments = {arg.name: arg for arg in description.get_launch_arguments()}
    assert set(arguments) >= {'device', 'headless', 'viewer'}
    assert [part.text for part in arguments['device'].default_value] == ['AUTO']
    assert [part.text for part in arguments['headless'].default_value] == ['auto']
    assert [part.text for part in arguments['viewer'].default_value] == ['rqt']


@pytest.mark.parametrize('device, engine', [
    ('AUTO', 'AUTO:GPU,CPU'),
    ('GPU', 'GPU'),
    ('CPU', 'CPU'),
])
def test_inference_engine(device, engine):
    assert launch.inference_engine(device) == engine


def test_device_not_available_lists_devices():
    error = launch.device_error('GPU', ['CPU', 'NPU'], ['GPU', 'CPU', 'AUTO'])
    assert "Device 'GPU' is not available" in error
    assert 'OpenVINO devices: CPU, NPU.' in error
    assert 'Use device:=AUTO or one of: CPU.' in error


@pytest.mark.parametrize('device, available', [
    ('AUTO', ['CPU']),
    ('GPU', ['CPU', 'GPU']),
    ('CPU', None),
])
def test_device_usable(device, available):
    assert launch.device_error(device, available, ['GPU', 'CPU', 'AUTO']) is None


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
    with (PACKAGE_DIR / 'param' / 'object_segmentation_pipeline.yaml').open() as file:
        model = yaml.safe_load(file)['Pipelines'][0]['infers'][0]['model']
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
