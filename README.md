# BlockTypeSupportsNgspice

Plugin of the engine of PySysLink that simulates circuits with the shared library of ngspice.

It is part of [PySysLink](https://github.com/PySysLink), an open source framework for the simulation of dynamic systems, and it is installed with [PySysLinkBaseBundle](https://github.com/PySysLink/PySysLinkBaseBundle). To use it, see the [installation](https://pysyslink.readthedocs.io/en/latest/installation.html) and the page of the [Ngspice block](https://pysyslink.readthedocs.io/en/latest/blocks/ngspice_library/Ngspice.html).

This page is for the developers of this repository.

## How it works

- The library of ngspice is loaded when a block is created, so it is not needed to build the plugin.
- ngspice has its state in global variables, so each block needs its own library. The block loads a temporary copy of the file when the library is already in use. The XSPICE code models are shared by all the blocks of the process.
- The block is discrete, and ngspice chooses its own steps between two samples. The block gives the values of the `external` sources, and reads the vectors at each sample.

The high level block, in `toolkit_ngspice_plugin`, finds the library and reads the sources and the vectors of the netlist. The low level one has these properties:

| Name | Type | Meaning |
| --- | --- | --- |
| `NetlistPath` | string | Path to a netlist containing a `.tran` analysis. |
| `NgspiceLibraryPath` | string | Path to the ngspice shared library. If it is empty, the one that the system finds. |
| `InputSources` | string[] | Ordered independent voltage/current source names driven by input ports. |
| `OutputVectors` | string[] | Ordered ngspice transient vectors read into output ports. |
| `SampleTime` | double | PySysLink discrete step in seconds; `-1` inherits a discrete step. |

## Building and testing

The simplest way is to build all the components together, with [PySysLinkBaseBundle](https://github.com/PySysLink/PySysLinkBaseBundle#building-from-the-sources). To build only this one, PySysLinkBase has to be installed:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
```

The tests use the ngspice library that the system finds, and they are skipped
if there is none. To use another one, configure with
`-DNGSPICE_TEST_LIBRARY_PATH=/path/to/libngspice.so`. In Windows it is `ngspice.dll`, or
`libngspice-0.dll` in MSYS2.

## License

[GNU General Public License, version 3](LICENSE), with the [PySysLink Plugin Exception](PLUGIN_EXCEPTION.md): the plugins that
add blocks to PySysLink can have any license, also a proprietary one.
