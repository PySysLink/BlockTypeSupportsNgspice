# BlockTypeSupportsNgspice

PySysLink block type support for transient simulations of circuits with ngspice,
through its shared library.

## Requirements and build

The PySysLinkBase development package must be installed. ngspice is not needed
to build the plugin, it is loaded when a block is created.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build
```

The tests use the ngspice library that the system finds, and they are skipped
if there is none. To use another one, configure with
`-DNGSPICE_TEST_LIBRARY_PATH=/path/to/libngspice.so`.

## Block configuration

The `Ngspice` block has these configuration values:

| Name | Type | Meaning |
| --- | --- | --- |
| `NetlistPath` | string | Path to a netlist containing a `.tran` analysis. |
| `NgspiceLibraryPath` | string | Path to the ngspice shared library. If it is empty, the one that the system finds. |
| `InputSources` | string[] | Ordered independent voltage/current source names driven by input ports. |
| `OutputVectors` | string[] | Ordered ngspice transient vectors read into output ports. |
| `SampleTime` | double | PySysLink discrete step in seconds; `-1` inherits a discrete step. |

Use ngspice's `external` source form for each driven source, for example
`Vdrive in 0 dc 0 external` or `Iload out 0 dc 0 external`. A netlist might
include:

```spice
Transient RC circuit
Vdrive in 0 dc 0 external
R1 in out 1k
C1 out 0 1u
.tran 1u 10m
.end
```

For node voltages request `v(out)`, and for branch currents `i(Vdrive)`. Other
device vectors can be requested by their ngspice names when they are present in
the transient analysis; use `.save` when needed. If a vector does not exist, the
error lists the available ones.

### Timing

The block is discrete, and ngspice chooses its own steps between two samples.

- The outputs at each sample are the ones of the circuit at that time. The
  inputs are held between samples.
- The simulation starts at the operating point with all the external sources
  at 0, and the first inputs are applied just after it, like when a circuit is
  switched on. Use `uic` in the `.tran` line to start from the initial
  conditions of the components. ngspice does not solve the circuit at time
  0 then, so the first outputs are the ones after a very short step.
- An input only changes the circuit after its sample. So in a circuit without
  dynamics, like a voltage divider, the output has a delay of one sample.
- The stop time of the `.tran` line must cover the simulation of PySysLink, and
  its start time must be 0. The other values only affect to the accuracy of
  ngspice: the maximum step (the fourth one) is, by default, the stop time
  divided by 50 or the first value, and `SampleTime` also limits it.

### Several blocks

ngspice has its state in global variables, so each block needs its own library.
The block loads a temporary copy of the file when the library is already in use.
The XSPICE code models are shared by all the blocks of the process, so it is
better to use them in only one block.

Netlists must not contain a `.control` section, because the block controls the
simulation. Circuit rewinds, and AC/DC analyses are not supported.

## Toolkit high-level block

The installed `toolkit_ngspice_plugin` adds an `Ngspice` high-level block. Set
`NetlistPath`, choose the netlist's `external` voltage/current sources in
`InputSources`, choose transient vectors such as `v(out)` and `i(Vdrive)` in
`OutputVectors`, and set `SampleTime`. Its block inspector lists detected
external sources, transient directives, circuit elements, and node-voltage
suggestions.

By default, the plugin searches common Linux library directories for
`libngspice.so`. To use another installation, add a path to the model's toolkit
configuration file:

```yaml
ngspice_library_path: /path/to/libngspice.so
```

Relative library paths are resolved relative to the toolkit configuration file.
