# PySysLink Plugin Exception, version 1.0

Copyright (C) 2026 Pello Usabiaga

This is an additional permission under section 7 of the GNU General Public
License, version 3 ("GPLv3"). It applies to all the files of this repository
that are licensed under GPLv3 (the "Program").

## 1. Definitions

"PySysLink" is the Program together with the other programs that the copyright
holders of the Program publish as part of the PySysLink project, and modified
versions of any of them.

The "Plugin Interfaces" are the means that PySysLink offers to add blocks to it:

- the C++ headers, libraries and CMake packages that it installs,
- the functions that it looks for in the shared libraries that it loads,
- the Python modules of `pysyslink_toolkit`, including the classes that are
  made to be inherited from, and
- the formats of its manifest, configuration and model files.

A "Plugin" is a work that meets all of these conditions:

- its purpose is to add block types, block libraries, or support for new kinds
  of blocks to PySysLink,
- it uses the Program only through the Plugin Interfaces,
- it is made to be loaded by PySysLink, and does not run simulations or edit
  models without it, and
- it is not a modified version of the Program, and does not contain source code
  copied from it, other than Interface Material.

"Interface Material" is the part of the Program that becomes part of a Plugin
through the normal use of the Plugin Interfaces. This includes code from the
headers (macros, templates and inline functions), object code from the
libraries that the Plugin links to, and code that PySysLink generates when it
builds a block.

## 2. Permission

As an additional permission under GPLv3 section 7, the copyright holders of the
Program give you permission to:

a) link or combine a Plugin with the Program, statically or dynamically, and
   convey the Plugin, including its Interface Material, under terms of your
   choice, which can be proprietary, without providing its source code; and

b) convey the Program together with Plugins, for example in the same installer,
   without GPLv3 applying to the Plugins because of it.

## 3. Limits

a) The Program is still under GPLv3. If you convey it, modified or not, alone or
   together with Plugins, you must comply with GPLv3 for it, including providing
   its source code.

b) If the Interface Material of a Plugin comes from a version of the Program that
   you modified, you must provide the source code of that modified version under
   GPLv3 to those who receive the Plugin.

c) This permission does not cover works that are not Plugins, such as an
   application that includes the simulation engine.

d) This permission only covers the material of the copyright holders of the
   Program. Third-party software keeps its own license.

## 4. Modified versions

If you modify the Program, you may extend this exception to your version, but you
are not obligated to do so. If you do not wish to do so, delete this file and the
references to it from your version.
