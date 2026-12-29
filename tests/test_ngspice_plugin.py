"""Tests of the toolkit plugin. They do not need ngspice."""

import json
from pathlib import Path

import pytest

from pysyslink_toolkit.HighLevelBlock import HighLevelBlock
from pysyslink_toolkit.block_libraries.ParseBlockLibraries import (
    load_block_library_plugins_from_paths,
)

PLUGIN_DIRECTORY = Path(__file__).resolve().parents[1] / "toolkit_ngspice_plugin"

NETLIST = """* RC filter
Vdrive in 0 dc 0 external ; the input
R1 in out
+ 1k
* R2 in missing 1k
.include "load circuit.inc"
.tran 1m 20m
.end
"""


@pytest.fixture(scope="module")
def plugin():
    return next(
        plugin
        for plugin in load_block_library_plugins_from_paths([str(PLUGIN_DIRECTORY)])
        if Path(plugin.block_library_plugin_config.yaml_filename).parent == PLUGIN_DIRECTORY
    )


@pytest.fixture
def pslk_path(tmp_path):
    (tmp_path / "circuits").mkdir()
    (tmp_path / "circuits" / "rc.cir").write_text(NETLIST)
    (tmp_path / "circuits" / "load circuit.inc").write_text("C1 out 0 1u\nIload out 0 dc 0 external\n")
    (tmp_path / "libngspice.so").touch()
    (tmp_path / "toolkit.yaml").write_text("ngspice_library_path: libngspice.so\n")
    path = tmp_path / "system.pslk"
    path.write_text(json.dumps({"toolkit_configuration_path": "toolkit.yaml"}))
    return path


def create_block(plugin, pslk_path, **values):
    config = plugin.get_block_type_config("ngspice_library", "Ngspice")
    values = {"NetlistPath": "circuits/rc.cir", **values}
    properties = {
        name: {"type": value.type, "value": values.pop(name, value.defaultValue)}
        for name, value in config.configurationValues.items()
    }
    assert not values
    block = HighLevelBlock.from_dict(
        {
            "id": "block-id", "label": "my block", "inputPorts": 0, "inputPortTypes": [], "outputPorts": 0,
            "outputPortTypes": [], "blockLibrary": "ngspice_library", "blockType": "Ngspice", "properties": properties,
        },
        {},
    )
    render = plugin.get_block_render_information(block, str(pslk_path))
    block.input_ports, block.output_ports = render.input_ports, render.output_ports
    block.input_port_types, block.output_port_types = render.input_port_types, render.output_port_types
    return block, render


def compile_block(plugin, pslk_path, **values):
    block, _ = create_block(plugin, pslk_path, **values)
    return plugin.compile_block(block, str(pslk_path)).blocks[0].to_dict()


def test_compiled_block(plugin, pslk_path):
    block = compile_block(
        plugin, pslk_path, InputSources=["Vdrive", "iload"], OutputVectors=["v(out)"], SampleTime="1 / 1000"
    )
    assert block == {
        "Id[string]": "block-id",
        "Name[string]": "Ngspice my block Low Level",
        "BlockType[string]": "Ngspice",
        "BlockClass[string]": "NgspiceBlocks/Ngspice",
        "InputPortNumber[int]": 2,
        "InputPortTypes[vector<string>]": ["FullySupportedSignalValue.double"] * 2,
        "OutputPortNumber[int]": 1,
        "OutputPortTypes[vector<string>]": ["FullySupportedSignalValue.double"],
        "NetlistPath[string]": str(pslk_path.parent / "circuits" / "rc.cir"),
        "NgspiceLibraryPath[string]": str(pslk_path.parent / "libngspice.so"),
        "InputSources[vector<string>]": ["Vdrive", "iload"],
        "OutputVectors[vector<string>]": ["v(out)"],
        "SampleTime[double]": 0.001,
    }


def test_reserved_name_of_the_toolkit_configuration(plugin, pslk_path):
    pslk_path.write_text("{}")
    (pslk_path.parent / "toolkit.yaml").rename(pslk_path.parent / "toolkit_config.yaml")
    block = compile_block(plugin, pslk_path, OutputVectors=["v(out)"])
    assert block["NgspiceLibraryPath[string]"] == str(pslk_path.parent / "libngspice.so")


def test_port_labels(plugin, pslk_path):
    _, render = create_block(plugin, pslk_path, InputSources=["Vdrive"], OutputVectors=["v(out)", "i(Vdrive)"])
    assert render.input_port_labels == ["Vdrive"]
    assert render.output_port_labels == ["v(out)", "i(Vdrive)"]


@pytest.mark.parametrize("sources, message", [
    (["R1"], "must name external V/I sources"),
    (["missing"], "must name external V/I sources"),
    (["Vdrive", "vdrive"], "duplicate names"),
])
def test_wrong_input_sources(plugin, pslk_path, sources, message):
    with pytest.raises(ValueError, match=message):
        compile_block(plugin, pslk_path, InputSources=sources)


def test_missing_files(plugin, pslk_path):
    with pytest.raises(ValueError, match="NetlistPath must not be empty"):
        compile_block(plugin, pslk_path, NetlistPath="")
    with pytest.raises(FileNotFoundError, match="missing.cir"):
        compile_block(plugin, pslk_path, NetlistPath="missing.cir")
    (pslk_path.parent / "libngspice.so").unlink()
    with pytest.raises(FileNotFoundError, match="Configured ngspice library"):
        compile_block(plugin, pslk_path)


def test_html(plugin, pslk_path):
    html = plugin.get_block_html(create_block(plugin, pslk_path)[0], str(pslk_path))
    for text in ("<h2>RC filter</h2>", "sources (2)", "<td>v(in)</td>", "<td>v(out)</td>", "<td>R1 in out 1k</td>"):
        assert text in html
    assert "v(missing)" not in html
