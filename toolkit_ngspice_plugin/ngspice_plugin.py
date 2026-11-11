import ctypes.util
import glob
import html
import json
import os
from pathlib import Path
import shutil

import yaml
import pysyslink_toolkit
from pysyslink_toolkit.BlockRenderInformation import BlockRenderInformation
from pysyslink_toolkit.HighLevelBlock import HighLevelBlock
from pysyslink_toolkit.LowLevelBlockStructure import LowLevelBlock, LowLevelBlockStructure


class NgspicePlugin(pysyslink_toolkit.BlockLibraryPlugin):
    def __init__(self, block_library_plugin_config):
        super().__init__(block_library_plugin_config)
        self._library_indices = {}
        self._next_library_index = 1

    def _compile_block(
        self, high_level_block: HighLevelBlock, pslk_path: str
    ) -> LowLevelBlockStructure:
        netlist_path = self._get_netlist_path(high_level_block, pslk_path)
        inspection = self._inspect_netlist(netlist_path)
        input_sources = self._get_property_value(
            high_level_block, "InputSources", []
        )
        output_vectors = self._get_property_value(
            high_level_block, "OutputVectors", []
        )
        self._validate_input_sources(input_sources, inspection, netlist_path)

        library_path = self._copy_library(
            high_level_block, pslk_path
        )
        block = LowLevelBlock(
            id=high_level_block.id,
            name=f"Ngspice {high_level_block.label} Low Level",
            block_type="Ngspice",
            block_class="NgspiceBlocks/Ngspice",
            input_port_number=high_level_block.input_ports,
            input_port_types=[
                port_type.to_string()
                for port_type in high_level_block.input_port_types
            ],
            output_port_number=high_level_block.output_ports,
            output_port_types=[
                port_type.to_string()
                for port_type in high_level_block.output_port_types
            ],
            **{
                "NetlistPath[string]": str(netlist_path),
                "NgspiceLibraryPath[string]": library_path,
                "InputSources[vector<string>]": list(input_sources),
                "OutputVectors[vector<string>]": list(output_vectors),
                "SampleTime[double]": self._get_property_value(
                    high_level_block, "SampleTime", -1
                ),
            },
        )

        port_map = {}
        for port_index in range(high_level_block.input_ports):
            port_map[("input", port_index)] = (block.id, port_index)
        for port_index in range(high_level_block.output_ports):
            port_map[("output", port_index)] = (block.id, port_index)

        return LowLevelBlockStructure([block], [], port_map)

    def _get_block_render_information(
        self, high_level_block: HighLevelBlock, pslk_path: str
    ) -> BlockRenderInformation:
        render_information = super()._get_block_render_information(
            high_level_block, pslk_path
        )
        input_sources = self._get_property_value(
            high_level_block, "InputSources", []
        )
        output_vectors = self._get_property_value(
            high_level_block, "OutputVectors", []
        )
        if len(input_sources) == render_information.input_ports:
            render_information.input_port_labels = list(input_sources)
        if len(output_vectors) == render_information.output_ports:
            render_information.output_port_labels = list(output_vectors)
        return render_information

    def _get_block_html(
        self, high_level_block: HighLevelBlock, pslk_path: str
    ) -> str:
        configured_path = self._get_property_value(
            high_level_block, "NetlistPath", ""
        )
        if not configured_path:
            return "<div class='ngspice-error'>No NetlistPath specified.</div>"

        try:
            netlist_path = self._get_netlist_path(high_level_block, pslk_path)
            inspection = self._inspect_netlist(netlist_path)
        except (OSError, ValueError) as error:
            return (
                "<div class='ngspice-error'>"
                f"Unable to inspect netlist: {html.escape(str(error))}"
                "</div>"
            )

        def table(title, header, rows):
            if not rows:
                return f"<h3>{html.escape(title)}</h3><p>None found.</p>"
            table_rows = "".join(
                "<tr>" + "".join(
                    f"<td>{html.escape(str(value))}</td>" for value in row
                ) + "</tr>"
                for row in rows
            )
            table_header = "".join(
                f"<th>{html.escape(column)}</th>" for column in header
            )
            return (
                f"<h3>{html.escape(title)} ({len(rows)})</h3>"
                f"<table><tr>{table_header}</tr>{table_rows}</table>"
            )

        transient_rows = [
            [directive] for directive in inspection["transient_directives"]
        ]
        external_rows = [
            [name, line] for name, line in inspection["external_sources"]
        ]
        node_rows = [[f"v({node})"] for node in inspection["nodes"]]
        element_rows = [
            [name, kind, line]
            for name, kind, line in inspection["elements"]
        ]
        return (
            "<style>"
            ".ngspice-info{font-family:sans-serif;font-size:13px}"
            ".ngspice-info table{border-collapse:collapse;width:100%;margin:6px 0}"
            ".ngspice-info th,.ngspice-info td{border:1px solid #ccc;"
            "padding:4px 6px;text-align:left;vertical-align:top}"
            ".ngspice-info th{background:#eee}"
            ".ngspice-info code{font-family:monospace;white-space:pre-wrap}"
            ".ngspice-error{padding:10px;border:1px solid #d66}"
            "</style>"
            "<div class='ngspice-info'>"
            f"<h2>{html.escape(inspection['title'])}</h2>"
            f"<p>Netlist: <code>{html.escape(str(netlist_path))}</code></p>"
            + table("Transient analysis", ["Directive"], transient_rows)
            + table("External voltage/current sources", ["Source", "Netlist"], external_rows)
            + table("Suggested node-voltage outputs", ["Vector"], node_rows)
            + table("Circuit elements", ["Name", "Type", "Netlist"], element_rows)
            + "</div>"
        )

    @staticmethod
    def _get_property_value(block, property_name, default=None):
        property_value = block.properties.get(property_name)
        if property_value is None:
            return default
        if isinstance(property_value, dict):
            return property_value.get("value", default)
        return property_value

    def _get_netlist_path(self, block, pslk_path):
        configured_path = self._get_property_value(block, "NetlistPath", "")
        if not configured_path:
            raise ValueError("NetlistPath must not be empty")
        path = Path(configured_path)
        if not path.is_absolute():
            path = Path(pslk_path).resolve().parent / path
        path = path.resolve()
        if not path.is_file():
            raise FileNotFoundError(f"Ngspice netlist does not exist: {path}")
        return path

    @staticmethod
    def _logical_netlist_lines(netlist_path):
        logical_lines = []
        for raw_line in netlist_path.read_text(encoding="utf-8").splitlines():
            stripped = raw_line.lstrip()
            if not stripped or stripped.startswith("*"):
                continue
            line = raw_line.split("$", 1)[0].strip()
            if not line:
                continue
            if line.startswith("+") and logical_lines:
                logical_lines[-1] += " " + line[1:].strip()
            else:
                logical_lines.append(line)
        return logical_lines

    def _inspect_netlist(self, netlist_path):
        lines = self._logical_netlist_lines(netlist_path)
        title = next((line for line in lines if line), netlist_path.name)
        elements = []
        external_sources = []
        nodes = set()
        transient_directives = []
        terminal_count = {
            "r": 2, "c": 2, "l": 2, "v": 2, "i": 2, "d": 2,
            "q": 3, "j": 3, "m": 4, "e": 4, "g": 4,
        }

        for line in lines[1:]:
            tokens = line.split()
            if not tokens:
                continue
            name = tokens[0]
            lowered_name = name.lower()
            if lowered_name == ".tran":
                transient_directives.append(line)
                continue
            if name.startswith("."):
                continue

            kind = name[0].upper()
            elements.append((name, kind, line))
            if kind in ("V", "I") and any(
                token.lower() == "external" for token in tokens[1:]
            ):
                external_sources.append((name, line))

            expected_nodes = terminal_count.get(lowered_name[0], 0)
            for node in tokens[1:1 + expected_nodes]:
                if node.lower() not in ("0", "gnd"):
                    nodes.add(node)

        return {
            "title": title,
            "elements": elements,
            "external_sources": external_sources,
            "nodes": sorted(nodes, key=str.casefold),
            "transient_directives": transient_directives,
        }

    @staticmethod
    def _validate_input_sources(input_sources, inspection, netlist_path):
        if not isinstance(input_sources, (list, tuple)):
            raise ValueError("InputSources must be a list of source names")
        external_names = {
            name.casefold() for name, _ in inspection["external_sources"]
        }
        selected_names = [str(name) for name in input_sources]
        duplicates = {
            name.casefold()
            for name in selected_names
            if sum(candidate.casefold() == name.casefold()
                   for candidate in selected_names) > 1
        }
        if duplicates:
            raise ValueError(
                "InputSources contains duplicate names: "
                + ", ".join(sorted(duplicates))
            )
        invalid = [
            name for name in selected_names
            if name.casefold() not in external_names
        ]
        if invalid:
            raise ValueError(
                f"InputSources must name external V/I sources declared in "
                f"{netlist_path}: {', '.join(invalid)}"
            )

    def _copy_library(self, block, pslk_path):
        block_id = block.id
        if block_id not in self._library_indices:
            self._library_indices[block_id] = self._next_library_index
            self._next_library_index += 1
        index = self._library_indices[block_id]

        source = self._get_ngspice_library_path(pslk_path)
        build_directory = (
            Path(pslk_path).resolve().parent
            / "build"
            / "ngspice"
            / Path(pslk_path).stem
        )
        build_directory.mkdir(parents=True, exist_ok=True)
        destination = build_directory / f"libngspice_{index}.so"
        shutil.copy2(source, destination)
        return str(destination)

    def _get_ngspice_library_path(self, pslk_path):
        toolkit_config_path = self._get_toolkit_config_path(pslk_path)
        if toolkit_config_path is not None:
            with toolkit_config_path.open("r", encoding="utf-8") as config_file:
                toolkit_config = yaml.safe_load(config_file) or {}
            configured_path = (
                toolkit_config.get("ngspice_library_path")
                or toolkit_config.get("NgspiceLibraryPath")
            )
            if configured_path:
                path = Path(configured_path)
                if not path.is_absolute():
                    path = toolkit_config_path.parent / path
                path = path.resolve()
                if not path.is_file():
                    raise FileNotFoundError(
                        f"Configured ngspice library does not exist: {path}"
                    )
                return path

        for path in self._default_library_candidates():
            if path.is_file():
                return path.resolve()
        raise FileNotFoundError(
            "Could not locate libngspice.so. Set ngspice_library_path in "
            "the toolkit configuration file."
        )

    @staticmethod
    def _get_toolkit_config_path(pslk_path):
        with Path(pslk_path).open("r", encoding="utf-8") as pslk_file:
            system_configuration = json.load(pslk_file)
        configured_path = system_configuration.get(
            "toolkit_configuration_path"
        )
        if not configured_path:
            return None
        path = Path(configured_path)
        if not path.is_absolute():
            path = Path(pslk_path).resolve().parent / path
        path = path.resolve()
        if not path.is_file():
            raise FileNotFoundError(
                f"Toolkit configuration does not exist: {path}"
            )
        return path

    @staticmethod
    def _default_library_candidates():
        candidates = []
        library_name = ctypes.util.find_library("ngspice")
        if library_name and os.path.isabs(library_name):
            candidates.append(Path(library_name))

        search_directories = [
            Path("/usr/lib"),
            Path("/usr/lib64"),
            Path("/usr/local/lib"),
            Path("/usr/local/lib64"),
            Path("/lib"),
            Path("/lib64"),
        ]
        for directory in search_directories:
            candidates.extend(
                Path(path)
                for path in glob.glob(str(directory / "libngspice.so*"))
            )
            candidates.extend(
                Path(path)
                for path in glob.glob(
                    str(directory / "*" / "libngspice.so*")
                )
            )

        if library_name and not os.path.isabs(library_name):
            candidates = [
                candidate for candidate in candidates
                if candidate.name == library_name
            ] + candidates

        unique_candidates = {}
        for candidate in candidates:
            unique_candidates[str(candidate)] = candidate
        return sorted(
            unique_candidates.values(),
            key=lambda path: (
                path.name != "libngspice.so",
                len(path.name),
                str(path),
            ),
        )
